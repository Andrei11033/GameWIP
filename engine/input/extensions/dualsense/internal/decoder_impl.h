/// @file decoder_impl.h
/// @brief Private DualSense decoder state and operations.
#pragma once

#include "input/decoder.h"
#include "input/extensions/dualsense/internal/protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace GameWIP::Input::Extensions::DualSense::Internal
{
    using OperationResult = GameWIP::Status::Types::Result<void>;
    using StatusCode = GameWIP::Status::Types::Code;

    constexpr std::uint8_t kMaximumFeatureAttempts = 2;

    enum class FeatureReportKind : std::uint8_t
    {
        None,
        PairingInfo,
        Calibration
    };

    struct NativeElementState
    {
        BackendElementRef element{};
        bool suppressed = false;
    };

    struct DeviceState
    {
        // Backend source identity
        std::string persistentKey{};
        BackendSourceRef source{};
        Types::BackendKind backend = Types::BackendKind::Synthetic;
        Types::IdentityConfidence identityConfidence = Types::IdentityConfidence::None;
        bool connected = true;
        bool edge = false;

        // Decoder-owned controls and latest report
        std::vector<NativeElementState> nativeElements{};
        Protocol::DecodedState lastValues{};
        std::uint8_t lastBluetoothSequence = 0;
        bool ownsControls = false;
        bool elementsRegistered = false;
        bool hasValues = false;
        bool hasBluetoothSequence = false;

        // Feature reports and physical identity
        std::uint64_t pendingFeatureRequestId = 0;
        std::uint64_t retryAfterCapture = 0;
        Protocol::SensorCalibration calibration{};
        std::array<char, 12> pairingAddress{};
        FeatureReportKind pendingFeature = FeatureReportKind::None;
        std::uint8_t calibrationAttempts = 0;
        std::uint8_t pairingInfoAttempts = 0;
        std::uint8_t pairingBusyRetries = 0;
        std::uint8_t calibrationBusyRetries = 0;
        bool pairingFeatureUnavailable = false;
        bool calibrationFeatureUnavailable = false;
        bool pairingInfoReadThisConnection = false;
        bool hasPairingAddress = false;
        bool groupSubmitted = false;
    };

    /// @brief Reports whether a source is first among active sources with a refreshed pairing identity.
    [[nodiscard]] bool isFirstCurrentPairingSource(const std::vector<DeviceState> &states, std::size_t index) noexcept;

    /// @brief Collects known sources for a verified pairing identity.
    [[nodiscard]] bool collectPairingGroupSources(
        const std::vector<DeviceState> &states,
        std::size_t index,
        std::vector<BackendSourceRef> &sources,
        bool &alreadySubmitted);

    [[nodiscard]] inline OperationResult failure(StatusCode code) noexcept
    {
        return OperationResult::failure(GameWIP::Status::Types::Status(code));
    }

    [[nodiscard]] inline bool needsPairingInfoRead(const DeviceState &state) noexcept
    {
        return !state.pairingFeatureUnavailable && state.pairingInfoAttempts < kMaximumFeatureAttempts &&
               (!state.hasPairingAddress || !state.pairingInfoReadThisConnection);
    }

    [[nodiscard]] inline bool updatePairingIdentity(DeviceState &state, const std::array<char, 12> &address) noexcept
    {
        const bool changed = !state.hasPairingAddress || state.pairingAddress != address;
        state.pairingAddress = address;
        state.hasPairingAddress = true;
        if(changed)
        {
            state.groupSubmitted = false;
        }
        return changed;
    }

    inline void resetConnectionState(DeviceState &state) noexcept
    {
        state.hasValues = false;
        state.hasBluetoothSequence = false;
        state.pairingInfoReadThisConnection = false;
        state.pendingFeature = FeatureReportKind::None;
        state.pendingFeatureRequestId = 0;
        state.pairingInfoAttempts = 0;
        state.calibrationAttempts = 0;
        state.pairingBusyRetries = 0;
        state.calibrationBusyRetries = 0;
        state.retryAfterCapture = 0;
        state.pairingFeatureUnavailable = false;
        state.calibrationFeatureUnavailable = false;
    }

    [[nodiscard]] inline std::size_t findState(const std::vector<DeviceState> &states, BackendSourceRef source) noexcept
    {
        for(std::size_t index = 0; index < states.size(); ++index)
        {
            if(states[index].source == source)
            {
                return index;
            }
        }
        return states.size();
    }

    class DualSenseDecoder final : public Decoder
    {
    public:
        [[nodiscard]] OperationResult processBatch(const DecoderBatchView &batch, DecoderWriter &writer) noexcept override;
        [[nodiscard]] OperationResult start() noexcept override;
        void stop() noexcept override;

    private:
        [[nodiscard]] OperationResult addElements(DeviceState &state, DecoderWriter &writer);
        [[nodiscard]] OperationResult removeElements(DeviceState &state, DecoderWriter &writer);
        [[nodiscard]] OperationResult reportValues(
            DeviceState &state,
            const Protocol::DecodedState &values,
            Types::Timestamp timestamp,
            DecoderWriter &writer);
        [[nodiscard]] OperationResult processReports(std::span<const RawReportView> reports, DecoderWriter &writer);

        [[nodiscard]] OperationResult updateSources(std::span<const SourceChangeView> changes, DecoderWriter &writer);
        [[nodiscard]] OperationResult updateNativeElementInventory(std::span<const ElementChangeView> changes);
        [[nodiscard]] OperationResult suppressOwnedElements(DecoderWriter &writer);
        [[nodiscard]] OperationResult restoreNativeElements(DeviceState &state, DecoderWriter &writer);
        void applyFeatureReports(std::span<const FeatureReportView> reports) noexcept;
        [[nodiscard]] OperationResult scheduleFeatureReports(DecoderWriter &writer) noexcept;
        [[nodiscard]] OperationResult proposeGroups(DecoderWriter &writer);

        std::vector<DeviceState> states_{};
        std::vector<BackendSourceRef> groupSources_{};
        std::uint64_t captureCount_ = 0;
        std::size_t nextFeatureSource_ = 0;
    };
} // namespace GameWIP::Input::Extensions::DualSense::Internal
