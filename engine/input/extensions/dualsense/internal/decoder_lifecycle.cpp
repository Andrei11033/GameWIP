/// @file decoder_lifecycle.cpp
/// @brief Tracks DualSense sources, native controls, and optional Feature reports.
#include "input/extensions/dualsense/internal/decoder_impl.h"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <string_view>

namespace GameWIP::Input::Extensions::DualSense::Internal
{
    namespace
    {
        constexpr std::uint8_t kMaximumBusyRetries = 5;

        [[nodiscard]] bool supportsFeatureReports(Types::BackendKind backend) noexcept
        {
            return backend == Types::BackendKind::Win32Hid || backend == Types::BackendKind::LinuxHidraw;
        }

        [[nodiscard]] std::uint64_t retryDelay(std::uint8_t retries) noexcept
        {
            const std::uint8_t shift = std::min<std::uint8_t>(retries, kMaximumBusyRetries);
            return std::uint64_t{1} << shift;
        }

        void deferBusyRetry(DeviceState &state, FeatureReportKind kind, std::uint64_t captureCount) noexcept
        {
            std::uint8_t &retries = kind == FeatureReportKind::PairingInfo ? state.pairingBusyRetries : state.calibrationBusyRetries;
            bool &unavailable = kind == FeatureReportKind::PairingInfo ? state.pairingFeatureUnavailable : state.calibrationFeatureUnavailable;
            if(retries == kMaximumBusyRetries)
            {
                unavailable = true;
                return;
            }

            ++retries;
            const std::uint64_t delay = retryDelay(retries);
            state.retryAfterCapture =
                captureCount > std::numeric_limits<std::uint64_t>::max() - delay ? std::numeric_limits<std::uint64_t>::max() : captureCount + delay;
        }

        [[nodiscard]] std::string_view pairingKey(const DeviceState &state) noexcept
        {
            return {state.pairingAddress.data(), state.pairingAddress.size()};
        }

        [[nodiscard]] OperationResult publishDeviceMetadata(BackendSourceRef source, bool edge, DecoderWriter &writer) noexcept
        {
            const DeviceMetadataView metadata{
                .displayName = edge ? "DualSense Edge" : "DualSense",
                .categories = Types::DeviceCategory::GameController | Types::DeviceCategory::TouchSurface | Types::DeviceCategory::Sensor,
            };
            const auto result = writer.setDeviceMetadata(source, metadata);
            return result.ok() ? OperationResult::success() : OperationResult::failure(result.status());
        }

        [[nodiscard]] OperationResult clearDeviceMetadata(BackendSourceRef source, DecoderWriter &writer) noexcept
        {
            const auto result = writer.setDeviceMetadata(source, {});
            return result.ok() ? OperationResult::success() : OperationResult::failure(result.status());
        }

    } // namespace

    bool isFirstCurrentPairingSource(const std::vector<DeviceState> &states, std::size_t index) noexcept
    {
        if(index >= states.size())
        {
            return false;
        }

        const DeviceState &state = states[index];
        if(!state.connected || !state.hasPairingAddress || !state.pairingInfoReadThisConnection)
        {
            return false;
        }

        return std::none_of(
            states.begin(),
            states.begin() + static_cast<std::ptrdiff_t>(index),
            [&state](const DeviceState &candidate)
            {
                return candidate.connected && candidate.hasPairingAddress && candidate.pairingInfoReadThisConnection &&
                       candidate.pairingAddress == state.pairingAddress;
            });
    }

    bool collectPairingGroupSources(
        const std::vector<DeviceState> &states,
        std::size_t index,
        std::vector<BackendSourceRef> &sources,
        bool &alreadySubmitted)
    {
        sources.clear();
        alreadySubmitted = true;
        if(!isFirstCurrentPairingSource(states, index))
        {
            return false;
        }

        const DeviceState &leader = states[index];
        const bool identityRefreshPending = std::any_of(
            states.begin(),
            states.end(),
            [&leader](const DeviceState &candidate)
            {
                return candidate.connected && candidate.hasPairingAddress && !candidate.pairingInfoReadThisConnection &&
                       candidate.pairingAddress == leader.pairingAddress;
            });
        if(identityRefreshPending)
        {
            return false;
        }

        for(const DeviceState &candidate : states)
        {
            if(!candidate.hasPairingAddress || candidate.pairingAddress != leader.pairingAddress)
            {
                continue;
            }

            sources.push_back(candidate.source);
            alreadySubmitted = alreadySubmitted && candidate.groupSubmitted;
        }

        return sources.size() >= 2;
    }

    /// ------------------------------------------------------------
    /// Decoder lifecycle
    /// ------------------------------------------------------------

    OperationResult DualSenseDecoder::start() noexcept
    {
        states_.clear();
        groupSources_.clear();
        captureCount_ = 0;
        nextFeatureSource_ = 0;
        return OperationResult::success();
    }

    void DualSenseDecoder::stop() noexcept
    {
        states_.clear();
        groupSources_.clear();
        captureCount_ = 0;
        nextFeatureSource_ = 0;
    }

    OperationResult DualSenseDecoder::processBatch(const DecoderBatchView &batch, DecoderWriter &writer) noexcept
    {
        try
        {
            if(!batch.immediate && captureCount_ != std::numeric_limits<std::uint64_t>::max())
            {
                ++captureCount_;
            }

            // Apply completed reads before source changes can retire their state.
            applyFeatureReports(batch.featureReports);

            // Reconcile source and native-control lifecycles before decoding reports.
            if(auto result = updateSources(batch.sources, writer); !result.ok())
            {
                return result;
            }
            if(auto result = updateNativeElementInventory(batch.elements); !result.ok())
            {
                return result;
            }

            // Keep optional identity and calibration reads bounded and asynchronous.
            if(auto result = scheduleFeatureReports(writer); !result.ok())
            {
                return result;
            }

            // Publish only controls confirmed by a valid full state report.
            if(auto result = processReports(batch.rawReports, writer); !result.ok())
            {
                return result;
            }

            // Hide native duplicates only after the decoder owns that source.
            if(auto result = suppressOwnedElements(writer); !result.ok())
            {
                return result;
            }

            if(auto result = proposeGroups(writer); !result.ok())
            {
                return result;
            }
            return OperationResult::success();
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }
    }

    /// ------------------------------------------------------------
    /// Source and element changes
    /// ------------------------------------------------------------

    OperationResult DualSenseDecoder::updateSources(std::span<const SourceChangeView> changes, DecoderWriter &writer)
    {
        for(const SourceChangeView &change : changes)
        {
            const std::size_t index = findState(states_, change.source);
            const bool removed = change.change == DescriptorChange::Removed;
            const bool recognized = !removed && Protocol::isDualSense(change.descriptor);
            const bool edge = recognized && Protocol::isDualSenseEdge(change.descriptor);
            if(!recognized)
            {
                if(index == states_.size())
                {
                    continue;
                }

                DeviceState &state = states_[index];
                if(!removed)
                {
                    if(auto result = clearDeviceMetadata(change.source, writer); !result.ok())
                    {
                        return result;
                    }
                }
                if(auto result = removeElements(state, writer); !result.ok())
                {
                    return result;
                }
                if(auto result = restoreNativeElements(state, writer); !result.ok())
                {
                    return result;
                }
                states_.erase(states_.begin() + static_cast<std::ptrdiff_t>(index));
                continue;
            }

            if(index == states_.size())
            {
                states_.push_back({
                    .source = change.source,
                    .backend = change.descriptor.backend,
                    .identityConfidence = change.descriptor.identityConfidence,
                    .persistentKey = std::string{change.descriptor.persistentKey},
                    .connected = change.descriptor.connected,
                    .edge = edge,
                });
                if(auto result = publishDeviceMetadata(change.source, edge, writer); !result.ok())
                {
                    return result;
                }
                continue;
            }

            DeviceState &state = states_[index];
            const bool wasConnected = state.connected;
            const bool edgeChanged = state.edge != edge;
            const bool identityChanged = state.persistentKey != change.descriptor.persistentKey;

            // Preserve control identities through disconnects; Input marks their values unavailable until reports resume.
            if(state.elementsRegistered && edgeChanged)
            {
                if(auto result = removeElements(state, writer); !result.ok())
                {
                    return result;
                }
            }

            state.backend = change.descriptor.backend;
            state.identityConfidence = change.descriptor.identityConfidence;
            state.persistentKey.assign(change.descriptor.persistentKey);
            state.connected = change.descriptor.connected;
            state.edge = edge;
            if(edgeChanged)
            {
                if(auto result = publishDeviceMetadata(change.source, edge, writer); !result.ok())
                {
                    return result;
                }
            }

            if(identityChanged)
            {
                state.groupSubmitted = false;
            }

            // Reconnects start fresh report and transport intervals but retain learned identity and calibration.
            if(!wasConnected && state.connected)
            {
                resetConnectionState(state);
            }

            if(state.connected && state.ownsControls && !state.elementsRegistered)
            {
                if(auto result = addElements(state, writer); !result.ok())
                {
                    return result;
                }
            }
        }

        return OperationResult::success();
    }

    OperationResult DualSenseDecoder::updateNativeElementInventory(std::span<const ElementChangeView> changes)
    {
        for(const ElementChangeView &change : changes)
        {
            const std::size_t stateIndex = findState(states_, change.element.source);
            if(stateIndex == states_.size())
            {
                continue;
            }

            DeviceState &state = states_[stateIndex];
            const auto element = std::find_if(
                state.nativeElements.begin(),
                state.nativeElements.end(),
                [&change](const NativeElementState &candidate)
                {
                    return candidate.element == change.element;
                });

            if(change.change == DescriptorChange::Removed)
            {
                if(element != state.nativeElements.end())
                {
                    state.nativeElements.erase(element);
                }
                continue;
            }

            if(element == state.nativeElements.end())
            {
                state.nativeElements.push_back({.element = change.element});
            }
        }
        return OperationResult::success();
    }

    OperationResult DualSenseDecoder::suppressOwnedElements(DecoderWriter &writer)
    {
        for(DeviceState &candidate : states_)
        {
            bool owned = candidate.ownsControls;
            if(!owned && !candidate.persistentKey.empty())
            {
                owned = std::any_of(
                    states_.begin(),
                    states_.end(),
                    [&candidate](const DeviceState &source)
                    {
                        return source.ownsControls && source.persistentKey == candidate.persistentKey;
                    });
            }
            if(!owned)
            {
                continue;
            }

            for(NativeElementState &element : candidate.nativeElements)
            {
                if(element.suppressed)
                {
                    continue;
                }
                if(auto result = writer.suppressElement(element.element); !result.ok())
                {
                    return OperationResult::failure(result.status());
                }
                element.suppressed = true;
            }
        }
        return OperationResult::success();
    }

    OperationResult DualSenseDecoder::restoreNativeElements(DeviceState &state, DecoderWriter &writer)
    {
        const bool sharedWithOwner = !state.persistentKey.empty() && std::any_of(
                                                                         states_.begin(),
                                                                         states_.end(),
                                                                         [&state](const DeviceState &candidate)
                                                                         {
                                                                             return &candidate != &state && candidate.ownsControls &&
                                                                                    candidate.persistentKey == state.persistentKey;
                                                                         });
        if(sharedWithOwner)
        {
            return OperationResult::success();
        }

        for(NativeElementState &element : state.nativeElements)
        {
            if(!element.suppressed)
            {
                continue;
            }
            if(auto result = writer.restoreElement(element.element); !result.ok())
            {
                return OperationResult::failure(result.status());
            }
            element.suppressed = false;
        }
        return OperationResult::success();
    }

    /// ------------------------------------------------------------
    /// Feature reports and physical grouping
    /// ------------------------------------------------------------

    void DualSenseDecoder::applyFeatureReports(std::span<const FeatureReportView> reports) noexcept
    {
        for(const FeatureReportView &report : reports)
        {
            const std::size_t index = findState(states_, report.source);
            if(index == states_.size())
            {
                continue;
            }

            DeviceState &state = states_[index];
            if(state.pendingFeatureRequestId == 0 || state.pendingFeatureRequestId != report.requestId)
            {
                continue;
            }

            const FeatureReportKind kind = state.pendingFeature;
            state.pendingFeature = FeatureReportKind::None;
            state.pendingFeatureRequestId = 0;

            if(report.status.code() == StatusCode::ResourceBusy)
            {
                deferBusyRetry(state, kind, captureCount_);
                continue;
            }
            if(!report.status.ok())
            {
                if(kind == FeatureReportKind::PairingInfo)
                {
                    state.pairingFeatureUnavailable = true;
                }
                else if(kind == FeatureReportKind::Calibration)
                {
                    state.calibrationFeatureUnavailable = true;
                }
                continue;
            }

            if(kind == FeatureReportKind::PairingInfo)
            {
                std::array<char, 12> pairingAddress{};
                if(!Protocol::decodePairingInfo(report.bytes, pairingAddress))
                {
                    state.pairingFeatureUnavailable = true;
                    continue;
                }

                static_cast<void>(updatePairingIdentity(state, pairingAddress));
                state.pairingInfoReadThisConnection = true;
            }
            else if(kind == FeatureReportKind::Calibration)
            {
                if(!Protocol::decodeCalibration(report.bytes, state.calibration))
                {
                    state.calibrationFeatureUnavailable = true;
                }
            }
        }
    }

    OperationResult DualSenseDecoder::scheduleFeatureReports(DecoderWriter &writer) noexcept
    {
        if(states_.empty())
        {
            return OperationResult::success();
        }

        // Queue one read per callback so multiple devices remain bounded and fair.
        for(std::size_t offset = 0; offset < states_.size(); ++offset)
        {
            const std::size_t index = (nextFeatureSource_ + offset) % states_.size();
            DeviceState &state = states_[index];
            if(!state.connected || !supportsFeatureReports(state.backend) || state.pendingFeatureRequestId != 0 ||
               captureCount_ < state.retryAfterCapture)
            {
                continue;
            }

            FeatureReportKind kind = FeatureReportKind::None;
            std::uint8_t reportId = 0;
            // Read pairing info once per connection; Bluetooth needs it to enable enhanced reports.
            if(needsPairingInfoRead(state))
            {
                kind = FeatureReportKind::PairingInfo;
                reportId = Protocol::kPairingInfoReportId;
            }
            else if(!state.calibration.valid && !state.calibrationFeatureUnavailable && state.calibrationAttempts < kMaximumFeatureAttempts)
            {
                kind = FeatureReportKind::Calibration;
                reportId = Protocol::kCalibrationReportId;
            }
            if(kind == FeatureReportKind::None)
            {
                continue;
            }

            const auto request = writer.requestFeatureReport(state.source, reportId);
            if(!request.ok())
            {
                if(request.status().code() == StatusCode::ResourceBusy)
                {
                    deferBusyRetry(state, kind, captureCount_);
                    continue;
                }
                if(request.status().code() == StatusCode::OutOfMemory)
                {
                    return OperationResult::failure(request.status());
                }

                if(kind == FeatureReportKind::PairingInfo)
                {
                    state.pairingFeatureUnavailable = true;
                }
                else
                {
                    state.calibrationFeatureUnavailable = true;
                }
                continue;
            }

            state.pendingFeature = kind;
            state.pendingFeatureRequestId = request.value();
            state.retryAfterCapture = 0;
            if(kind == FeatureReportKind::PairingInfo)
            {
                ++state.pairingInfoAttempts;
            }
            else
            {
                ++state.calibrationAttempts;
            }
            nextFeatureSource_ = (index + 1) % states_.size();
            return OperationResult::success();
        }

        return OperationResult::success();
    }

    OperationResult DualSenseDecoder::proposeGroups(DecoderWriter &writer)
    {
        groupSources_.clear();
        for(std::size_t index = 0; index < states_.size(); ++index)
        {
            const DeviceState &state = states_[index];
            if(!state.connected || !state.hasPairingAddress)
            {
                continue;
            }

            bool alreadySubmitted = true;
            if(!collectPairingGroupSources(states_, index, groupSources_, alreadySubmitted) || alreadySubmitted)
            {
                continue;
            }

            if(auto result = writer.groupSources(pairingKey(state), groupSources_, Types::IdentityConfidence::DeviceUnique); !result.ok())
            {
                return OperationResult::failure(result.status());
            }
            for(DeviceState &candidate : states_)
            {
                if(candidate.hasPairingAddress && pairingKey(candidate) == pairingKey(state))
                {
                    candidate.groupSubmitted = true;
                }
            }
        }
        return OperationResult::success();
    }
} // namespace GameWIP::Input::Extensions::DualSense::Internal
