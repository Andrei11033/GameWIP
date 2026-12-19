/// @file batch.cpp
/// @brief Builds borrowed backend batches for Input decoders.

#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"

#include <algorithm>
#include <cstdint>
#include <new>
#include <variant>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(Status(code));
        }
    } // namespace

    GameWIP::Status::Types::Result<void> Internal::DecoderManager::process(SystemState &state, bool immediate) noexcept
    {
        const std::uint64_t currentDescriptorRevision = state.deviceRevision;
        const bool descriptorsChanged = !hasDescriptorRevision_ || currentDescriptorRevision != descriptorRevision_;

        proposalBatches_.clear();
        sourceChanges_.clear();
        elementChanges_.clear();
        observations_.clear();
        suppressedObservations_.clear();
        rawReports_.clear();
        rawReportsWithoutFields_.clear();

        if(immediate && !descriptorsChanged)
        {
            return GameWIP::Status::Types::Result<void>::success();
        }

        try
        {
            // Reconcile descriptors only after the backend inventory changes.
            if(descriptorsChanged)
            {
                if(auto result = updateDescriptors(state); !result.ok())
                {
                    return result;
                }
            }
            retireFeatureTransports();

            // Poll only opted-in asynchronous Feature requests.
            if(!immediate)
            {
                if(auto result = pollFeatureReports(); !result.ok())
                {
                    return result;
                }
            }

            if(!descriptorsChanged)
            {
                const bool hasPendingEvents =
                    (wantsSourceObservations() && !state.pendingEvents.empty() &&
                     state.pendingEvents.back().sequence > state.decoderProcessedSequence) ||
                    (!state.pendingDecoderEvents.empty() && state.pendingDecoderEvents.back().sequence > state.decoderProcessedSequence);
                const bool hasPendingRawReports = wantsRawReports() && state.decoderRawReportCursor < state.pendingRawReports.size();
                const bool hasFeatureCompletions = std::any_of(
                    entries_.begin(),
                    entries_.end(),
                    [](const Entry &entry)
                    {
                        return entry.enabled && !entry.completedFeatureReports.empty();
                    });
                if(!hasPendingEvents && !hasPendingRawReports && !hasFeatureCompletions && !state.pendingDiscontinuity)
                {
                    return GameWIP::Status::Types::Result<void>::success();
                }
            }

            // Build value and raw-report views once per frame capture.
            if(!immediate)
            {
                if(wantsSourceObservations())
                {
                    observations_.reserve(state.pendingEvents.size());
                    for(const Types::Event &event : state.pendingEvents)
                    {
                        if(event.sequence <= state.decoderProcessedSequence)
                        {
                            continue;
                        }

                        if(event.kind != Types::EventKind::ElementChanged && event.kind != Types::EventKind::ElementRepeated &&
                           event.kind != Types::EventKind::ElementInvalidated)
                        {
                            continue;
                        }

                        const Types::ElementEvent *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
                        if(elementEvent == nullptr)
                        {
                            continue;
                        }

                        const Types::ElementId id = state.resolveElementId(elementEvent->id);
                        if(id.slot == 0 || id.slot > elementRecordsBySlot_.size())
                        {
                            continue;
                        }

                        const std::uint32_t recordIndex = elementRecordsBySlot_[id.slot - 1];
                        if(recordIndex == 0 || recordIndex > elements_.size())
                        {
                            continue;
                        }
                        const DecoderElementRecord &element = elements_[recordIndex - 1];

                        observations_.push_back({
                            .sequence = event.sequence,
                            .element = element.id,
                            .kind = event.kind == Types::EventKind::ElementRepeated      ? ObservationKind::Repeat
                                    : event.kind == Types::EventKind::ElementInvalidated ? ObservationKind::Invalidated
                                                                                         : ObservationKind::Value,
                            .value = elementEvent->value,
                            .previousValue = elementEvent->previousValue,
                            .timestamp = event.timestamp,
                            .cause = event.cause,
                            .previousKnown = elementEvent->previousKnown,
                        });
                    }
                }

                suppressedObservations_.reserve(state.pendingDecoderEvents.size());
                for(const Types::Event &event : state.pendingDecoderEvents)
                {
                    if(event.sequence <= state.decoderProcessedSequence)
                    {
                        continue;
                    }
                    if(event.kind != Types::EventKind::ElementChanged && event.kind != Types::EventKind::ElementRepeated &&
                       event.kind != Types::EventKind::ElementInvalidated)
                    {
                        continue;
                    }

                    const Types::ElementEvent *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
                    if(elementEvent == nullptr)
                    {
                        continue;
                    }

                    const Types::ElementId id = state.resolveElementId(elementEvent->id);
                    if(id.slot == 0 || id.slot > elementRecordsBySlot_.size())
                    {
                        continue;
                    }

                    const std::uint32_t recordIndex = elementRecordsBySlot_[id.slot - 1];
                    if(recordIndex == 0 || recordIndex > elements_.size())
                    {
                        continue;
                    }
                    const DecoderElementRecord &element = elements_[recordIndex - 1];
                    if(!element.reported || state.findElement(id) == nullptr)
                    {
                        continue;
                    }

                    suppressedObservations_.push_back({
                        .sequence = event.sequence,
                        .element = element.id,
                        .kind = event.kind == Types::EventKind::ElementRepeated      ? ObservationKind::Repeat
                                : event.kind == Types::EventKind::ElementInvalidated ? ObservationKind::Invalidated
                                                                                     : ObservationKind::Value,
                        .value = elementEvent->value,
                        .previousValue = elementEvent->previousValue,
                        .timestamp = event.timestamp,
                        .cause = event.cause,
                        .previousKnown = elementEvent->previousKnown,
                    });
                }

                const bool wantsRawReports = std::any_of(
                    entries_.begin(),
                    entries_.end(),
                    [](const Entry &entry)
                    {
                        return entry.enabled && entry.options.rawReports;
                    });
                if(wantsRawReports)
                {
                    const std::size_t firstRawReport = std::min(state.decoderRawReportCursor, state.pendingRawReports.size());
                    rawReports_.reserve(state.pendingRawReports.size() - firstRawReport);
                    for(std::size_t index = firstRawReport; index < state.pendingRawReports.size(); ++index)
                    {
                        const Types::RawReport &report = state.pendingRawReports[index];
                        const Types::DeviceId deviceId = state.resolveDeviceId(report.device);
                        const DecoderSourceRecord *matchingSource = nullptr;
                        for(const DecoderSourceRecord &source : sources_)
                        {
                            if(source.descriptor.backend != report.backend)
                            {
                                continue;
                            }

                            const bool matches = report.sourcePersistentKey.empty() ? state.resolveDeviceId(source.device) == deviceId
                                                                                    : source.descriptor.persistentKey == report.sourcePersistentKey;
                            if(!matches)
                            {
                                continue;
                            }

                            if(matchingSource != nullptr)
                            {
                                matchingSource = nullptr;
                                break;
                            }
                            matchingSource = &source;
                        }

                        if(matchingSource != nullptr)
                        {
                            std::span<const Types::HidFieldValue> fields{};
                            if(index < state.pendingRawReportFieldRanges.size())
                            {
                                const Internal::RawReportFieldRange range = state.pendingRawReportFieldRanges[index];
                                if(range.offset <= state.pendingHidFields.size() && range.count <= state.pendingHidFields.size() - range.offset)
                                {
                                    fields = std::span<const Types::HidFieldValue>(state.pendingHidFields).subspan(range.offset, range.count);
                                }
                            }
                            rawReports_.push_back({
                                .source = matchingSource->id,
                                .backend = report.backend,
                                .timestamp = report.timestamp,
                                .bytes = report.bytes,
                                .fields = fields,
                            });
                        }
                    }
                }
            }

            const DecoderBatchView batch{
                .sources = sourceChanges_,
                .elements = elementChanges_,
                .observations = observations_,
                .rawReports = rawReports_,
                .featureReports = {},
                .immediate = immediate,
                .discontinuity = state.pendingDiscontinuity,
            };

            // Build one reusable view for decoders that need report bytes only.
            const bool hasFieldConsumer = wantsParsedHidFields();
            const bool hasByteOnlyConsumer = std::any_of(
                entries_.begin(),
                entries_.end(),
                [](const Entry &entry)
                {
                    return entry.enabled && entry.options.rawReports && !entry.options.parsedHidFields;
                });
            if(hasFieldConsumer && hasByteOnlyConsumer)
            {
                rawReportsWithoutFields_.reserve(rawReports_.size());
                for(const RawReportView &report : rawReports_)
                {
                    RawReportView byteOnlyReport = report;
                    byteOnlyReport.fields = {};
                    rawReportsWithoutFields_.push_back(byteOnlyReport);
                }
            }
            const auto processResult = process(batch);
            if(!processResult.ok())
            {
                return processResult;
            }

            descriptorRevision_ = currentDescriptorRevision;
            hasDescriptorRevision_ = true;
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }
    }

} // namespace GameWIP::Input
