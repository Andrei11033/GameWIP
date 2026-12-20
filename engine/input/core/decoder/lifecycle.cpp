/// @file lifecycle.cpp
/// @brief Manages registered Input decoders.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"

#include <algorithm>
#include <limits>
#include <new>
#include <utility>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        template <typename T> void releaseStorage(std::vector<T> &values) noexcept
        {
            std::vector<T>{}.swap(values);
        }

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(Status(code));
        }

        [[nodiscard]] bool hasRecords(const DecoderBatchView &batch) noexcept
        {
            return !batch.sources.empty() || !batch.elements.empty() || !batch.observations.empty() || !batch.rawReports.empty() ||
                   !batch.featureReports.empty() || batch.discontinuity;
        }

    } // namespace

    /// ------------------------------------------------------------
    /// Decoder registration and lifecycle
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> Internal::DecoderManager::add(
        std::string_view id,
        std::unique_ptr<Decoder> decoder,
        const DecoderOptions &options) noexcept
    {
        if(id.empty() || id.contains('\0') || decoder == nullptr || options.maximumProposals == 0 ||
           (options.parsedHidFields && !options.rawReports) ||
           (options.featureReports && (options.maximumPendingFeatureRequests == 0 || options.maximumPendingFeatureRequests > 256 ||
                                       options.maximumFeatureReportBytes == 0 || options.maximumFeatureReportBytes > 65536)))
        {
            return failure(StatusCode::InvalidArgument);
        }
        if(std::any_of(
               entries_.begin(),
               entries_.end(),
               [id](const Entry &entry)
               {
                   return entry.id == id;
               }))
        {
            return failure(StatusCode::AlreadyExists);
        }
        if(entries_.size() >= std::numeric_limits<decltype(Types::DecoderId::value)>::max())
        {
            return failure(StatusCode::SizeLimitExceeded);
        }

        try
        {
            Entry entry{};
            entry.token.value = static_cast<decltype(entry.token.value)>(entries_.size() + 1);
            entry.id = id;
            entry.decoder = std::move(decoder);
            entry.options = options;
            if(options.featureReports)
            {
                entry.featureTransports.reserve(options.maximumPendingFeatureRequests);
                entry.pendingFeatureRequests.reserve(options.maximumPendingFeatureRequests);
                entry.completedFeatureReports.reserve(options.maximumPendingFeatureRequests);
                entry.featureViews.reserve(options.maximumPendingFeatureRequests);
            }
            entries_.reserve(entries_.size() + 1);
            proposalBatches_.reserve(entries_.size() + 1);
            entries_.push_back(std::move(entry));
            return OperationResult::success();
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<void> Internal::DecoderManager::start() noexcept
    {
        failureCount_ = 0;
        failures_.clear();
        try
        {
            failures_.reserve(entries_.size());
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }

        proposalBatches_.clear();
        sources_.clear();
        elements_.clear();
        elementRecordsBySlot_.clear();
        sourceChanges_.clear();
        elementChanges_.clear();
        observations_.clear();
        rawReports_.clear();
        descriptorRevision_ = 0;
        hasDescriptorRevision_ = false;
        deviceMetadataDirty_ = false;
        standardIdsDirty_ = false;

        for(Entry &entry : entries_)
        {
            entry.enabled = true;
            entry.started = false;
            entry.cleanupPending = false;
            entry.proposals.clear();
            entry.elements.clear();
            entry.nativeSuppressions.clear();
            entry.deviceMetadata.clear();
            entry.standardIds.clear();
            entry.featureTransports.clear();
            entry.pendingFeatureRequests.clear();
            entry.completedFeatureReports.clear();
            entry.featureViews.clear();
            entry.outstandingFeatureRequests = 0;
            entry.nextFeatureRequestId = 1;

            const auto startResult = entry.decoder->start();
            if(startResult.ok())
            {
                entry.started = true;
                continue;
            }

            recordFailure(entry, Types::DecoderFailureStage::Start, startResult.status());
            entry.decoder->stop();
            entry.enabled = false;
            ++failureCount_;
        }
        return OperationResult::success();
    }

    void Internal::DecoderManager::stop() noexcept
    {
        for(auto iterator = entries_.rbegin(); iterator != entries_.rend(); ++iterator)
        {
            if(iterator->started)
            {
                iterator->decoder->stop();
                iterator->started = false;
            }
            releaseStorage(iterator->proposals);
            releaseStorage(iterator->elements);
            releaseStorage(iterator->featureTransports);
            releaseStorage(iterator->pendingFeatureRequests);
            releaseStorage(iterator->completedFeatureReports);
            releaseStorage(iterator->featureViews);
            releaseStorage(iterator->nativeSuppressions);
            releaseStorage(iterator->deviceMetadata);
            releaseStorage(iterator->standardIds);
            iterator->outstandingFeatureRequests = 0;
        }
        releaseStorage(proposalBatches_);
        releaseStorage(sources_);
        releaseStorage(elements_);
        releaseStorage(elementRecordsBySlot_);
        releaseStorage(sourceChanges_);
        releaseStorage(elementChanges_);
        releaseStorage(observations_);
        releaseStorage(suppressedObservations_);
        releaseStorage(entrySuppressedObservations_);
        releaseStorage(entryObservations_);
        releaseStorage(rawReports_);
        releaseStorage(rawReportsWithoutFields_);
        releaseStorage(failures_);
    }

    GameWIP::Status::Types::Result<void> Decoder::start() noexcept
    {
        return OperationResult::success();
    }

    void Decoder::stop() noexcept {}

    /// ------------------------------------------------------------
    /// Batch dispatch and failure cleanup
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> Internal::DecoderManager::process(const DecoderBatchView &batch)
    {
        proposalBatches_.clear();
        for(Entry &entry : entries_)
        {
            if(!entry.enabled)
            {
                continue;
            }

            DecoderBatchView decoderBatch = batch;
            const std::span<const ObservationView> visibleObservations =
                entry.options.sourceObservations ? batch.observations : std::span<const ObservationView>{};
            decoderBatch.observations = visibleObservations;
            if(!suppressedObservations_.empty())
            {
                entrySuppressedObservations_.clear();
                for(const ObservationView &observation : suppressedObservations_)
                {
                    const bool ownsSuppression = std::any_of(
                        entry.nativeSuppressions.begin(),
                        entry.nativeSuppressions.end(),
                        [&observation](const NativeElementSuppressionRecord &suppression)
                        {
                            return suppression.observeValues && suppression.element == observation.element;
                        });
                    if(ownsSuppression)
                    {
                        entrySuppressedObservations_.push_back(observation);
                    }
                }

                if(!entrySuppressedObservations_.empty())
                {
                    entryObservations_.clear();
                    if(entrySuppressedObservations_.size() > std::numeric_limits<std::size_t>::max() - visibleObservations.size())
                    {
                        return failure(StatusCode::SizeLimitExceeded);
                    }
                    entryObservations_.reserve(visibleObservations.size() + entrySuppressedObservations_.size());
                    std::size_t visibleIndex = 0;
                    std::size_t suppressedIndex = 0;
                    while(visibleIndex < visibleObservations.size() || suppressedIndex < entrySuppressedObservations_.size())
                    {
                        const bool haveVisible = visibleIndex < visibleObservations.size();
                        const bool haveSuppressed = suppressedIndex < entrySuppressedObservations_.size();
                        if(haveVisible &&
                           (!haveSuppressed || visibleObservations[visibleIndex].sequence < entrySuppressedObservations_[suppressedIndex].sequence))
                        {
                            entryObservations_.push_back(visibleObservations[visibleIndex++]);
                        }
                        else
                        {
                            entryObservations_.push_back(entrySuppressedObservations_[suppressedIndex++]);
                        }
                    }
                    decoderBatch.observations = entryObservations_;
                }
            }
            if(!entry.options.rawReports)
            {
                decoderBatch.rawReports = {};
            }
            else if(!entry.options.parsedHidFields && !rawReportsWithoutFields_.empty())
            {
                decoderBatch.rawReports = rawReportsWithoutFields_;
            }
            if(!entry.options.featureReports)
            {
                decoderBatch.featureReports = {};
            }
            else
            {
                entry.featureViews.clear();
                const std::size_t completedCount = entry.completedFeatureReports.size();
                if(completedCount > entry.outstandingFeatureRequests)
                {
                    return failure(StatusCode::InvalidData);
                }
                for(const Entry::CompletedFeatureReport &completion : entry.completedFeatureReports)
                {
                    entry.featureViews.push_back({
                        .source = completion.source,
                        .requestId = completion.requestId,
                        .status = completion.status,
                        .bytes = completion.bytes,
                    });
                }
                entry.outstandingFeatureRequests -= completedCount;
                decoderBatch.featureReports = entry.featureViews;
            }
            if(!hasRecords(decoderBatch))
            {
                continue;
            }

            entry.proposals.clear();
            Internal::DecoderWriterState writerState{
                .decoderId = entry.id,
                .proposals = &entry.proposals,
                .standardIdsDirty = &standardIdsDirty_,
                .maximumProposals = entry.options.maximumProposals,
                .immediate = batch.immediate,
                .featureReportsEnabled = entry.options.featureReports,
                .maximumPendingFeatureRequests = entry.options.maximumPendingFeatureRequests,
                .outstandingFeatureRequests = &entry.outstandingFeatureRequests,
                .nextFeatureRequestId = &entry.nextFeatureRequestId,
            };
            DecoderWriter writer{writerState};
            const auto result = entry.decoder->processBatch(decoderBatch, writer);
            if(!result.ok() || !writerState.failure.ok())
            {
                const bool writerFailed = !writerState.failure.ok();
                disableFailedDecoder(
                    entry,
                    writerFailed ? Types::DecoderFailureStage::Writer : Types::DecoderFailureStage::ProcessBatch,
                    writerFailed ? writerState.failure : result.status());
                entry.proposals.clear();
                if(writerState.failure.code() == StatusCode::OutOfMemory)
                {
                    return failure(StatusCode::OutOfMemory);
                }
                continue;
            }

            if(!entry.proposals.empty())
            {
                proposalBatches_.push_back({entry.id, entry.proposals});
            }

            entry.completedFeatureReports.clear();
            entry.featureViews.clear();
        }
        return OperationResult::success();
    }

    bool Internal::DecoderManager::hasEnabledDecoders() const noexcept
    {
        return std::any_of(
            entries_.begin(),
            entries_.end(),
            [](const Entry &entry)
            {
                return entry.enabled;
            });
    }

    bool Internal::DecoderManager::wantsSourceObservations() const noexcept
    {
        return std::any_of(
            entries_.begin(),
            entries_.end(),
            [](const Entry &entry)
            {
                return entry.enabled && entry.options.sourceObservations;
            });
    }

    bool Internal::DecoderManager::wantsRawReports() const noexcept
    {
        return std::any_of(
            entries_.begin(),
            entries_.end(),
            [](const Entry &entry)
            {
                return entry.enabled && entry.options.rawReports;
            });
    }

    bool Internal::DecoderManager::requestsRawReports() const noexcept
    {
        return std::any_of(
            entries_.begin(),
            entries_.end(),
            [](const Entry &entry)
            {
                return entry.options.rawReports;
            });
    }

    bool Internal::DecoderManager::wantsParsedHidFields() const noexcept
    {
        return std::any_of(
            entries_.begin(),
            entries_.end(),
            [](const Entry &entry)
            {
                return entry.enabled && entry.options.rawReports && entry.options.parsedHidFields;
            });
    }

    bool Internal::DecoderManager::requestsParsedHidFields() const noexcept
    {
        return std::any_of(
            entries_.begin(),
            entries_.end(),
            [](const Entry &entry)
            {
                return entry.options.rawReports && entry.options.parsedHidFields;
            });
    }

    bool Internal::DecoderManager::observesSuppressedElement(const SystemState &state, Types::ElementId element) const noexcept
    {
        const Types::ElementId resolvedElement = state.resolveElementId(element);
        return std::any_of(
            entries_.begin(),
            entries_.end(),
            [&state, resolvedElement](const Entry &entry)
            {
                return entry.enabled && std::any_of(
                                            entry.nativeSuppressions.begin(),
                                            entry.nativeSuppressions.end(),
                                            [&state, resolvedElement](const NativeElementSuppressionRecord &suppression)
                                            {
                                                return suppression.observeValues &&
                                                       state.resolveElementId(suppression.inputElement) == resolvedElement;
                                            });
            });
    }

    std::uint64_t Internal::DecoderManager::failureCount() const noexcept
    {
        return failureCount_;
    }

    std::span<const Types::DecoderFailureInfo> Internal::DecoderManager::failures() const noexcept
    {
        return failures_;
    }

    std::string_view Internal::DecoderManager::decoderName(Types::DecoderId id) const noexcept
    {
        if(!id.isValid())
        {
            return {};
        }

        const std::size_t index = static_cast<std::size_t>(id.value - 1);
        return index < entries_.size() && entries_[index].token == id ? std::string_view{entries_[index].id} : std::string_view{};
    }

    void Internal::DecoderManager::recordFailure(const Entry &entry, Types::DecoderFailureStage stage, GameWIP::Status::Types::Status status) noexcept
    {
        failures_.push_back({
            .decoderId = entry.id,
            .stage = stage,
            .status = std::move(status),
        });
    }

    void Internal::DecoderManager::disableFailedDecoder(
        Entry &entry,
        Types::DecoderFailureStage stage,
        GameWIP::Status::Types::Status status) noexcept
    {
        recordFailure(entry, stage, std::move(status));
        entry.enabled = false;
        entry.cleanupPending = true;
        entry.featureTransports.clear();
        entry.pendingFeatureRequests.clear();
        entry.completedFeatureReports.clear();
        entry.featureViews.clear();
        if(!entry.deviceMetadata.empty())
        {
            entry.deviceMetadata.clear();
            deviceMetadataDirty_ = true;
        }
        entry.outstandingFeatureRequests = 0;
        ++failureCount_;
        if(entry.started)
        {
            entry.decoder->stop();
            entry.started = false;
        }
    }

    /// ------------------------------------------------------------
    /// System integration
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status Internal::processDecoders(SystemState &state, bool immediate) noexcept
    {
        if(state.decoders == nullptr)
        {
            return {};
        }

        const auto updateRawCapture = [&state] noexcept
        {
            state.captureDecoderSourceObservations = state.decoders->wantsSourceObservations();
            const bool enabled = state.captureRawReportsRequested || state.decoders->wantsRawReports();
            state.configuration.captureRawReports = enabled;
            state.captureParsedHidFields = state.decoders->wantsParsedHidFields();
            if(!enabled)
            {
                std::vector<Types::RawReport> empty{};
                state.pendingRawReports.swap(empty);
                std::vector<Types::HidFieldValue> emptyFields{};
                state.pendingHidFields.swap(emptyFields);
                std::vector<RawReportFieldRange> emptyRanges{};
                state.pendingRawReportFieldRanges.swap(emptyRanges);
                state.decoderRawReportCursor = 0;
            }
            else if(!state.captureParsedHidFields)
            {
                state.pendingHidFields.clear();
                state.pendingRawReportFieldRanges.clear();
            }
        };

        if(!state.decoders->hasEnabledDecoders())
        {
            const Status cleanupStatus = state.decoders->cleanupFailedDecoders(state);
            updateRawCapture();
            return cleanupStatus;
        }

        const auto processResult = state.decoders->process(state, immediate);
        state.health.totalDecoderFailures = state.decoders->failureCount();
        if(!processResult.ok())
        {
            updateRawCapture();
            return processResult.status();
        }

        const auto applyResult = state.decoders->apply(state);
        const Status cleanupStatus = state.decoders->cleanupFailedDecoders(state);
        if(!immediate)
        {
            state.decoderProcessedSequence = state.nextSequence - 1;
            state.decoderRawReportCursor = state.pendingRawReports.size();
        }
        state.health.totalDecoderFailures = state.decoders->failureCount();
        updateRawCapture();
        if(!cleanupStatus.ok())
        {
            return cleanupStatus;
        }
        return applyResult.ok() ? Status{} : applyResult.status();
    }
    void Internal::processDecodersImmediately(SystemState &state) noexcept
    {
        if(state.decoders != nullptr && state.pendingDecoderFailure.ok())
        {
            state.pendingDecoderFailure = processDecoders(state, true);
        }
    }
} // namespace GameWIP::Input
