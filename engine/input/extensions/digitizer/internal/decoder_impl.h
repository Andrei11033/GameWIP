/// @file decoder_impl.h
/// @brief Private generic HID Digitizer decoder state and operations.
#pragma once

#include "input/decoder.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    using OperationResult = GameWIP::Status::Types::Result<void>;

    enum class FieldKind : std::uint8_t
    {
        TipSwitch,
        SecondaryTipSwitch,
        BarrelSwitch,
        Eraser,
        TabletPick,
        InRange,
        Touch,
        Untouch,
        Tap,
        Quality,
        TouchValid,
        DataValid,
        Invert,
        SurfaceSwitch,
        ButtonSwitch,
        ContactIdentifier,
        X,
        Y,
        Pressure,
        BarrelPressure,
        SecondaryBarrelSwitch,
        TransducerIndex,
        BatteryStrength,
        XTilt,
        YTilt,
        Azimuth,
        Altitude,
        Twist,
        Width,
        Height,
        ContactCount,
        ContactCountMaximum,
        DeviceMode,
        DeviceIdentifier,
        PadType,
        LatencyMode,
        MechanicalForce,
        DigitizerButton,
        GenericDigitizerValue,
        ScanTime,
        Count
    };

    enum class OutputKind : std::uint8_t
    {
        Active,
        InRange,
        Quality,
        TouchValid,
        ContactIdentifier,
        Position,
        Pressure,
        BarrelPressure,
        SecondaryBarrelSwitch,
        Touch,
        Untouch,
        Tap,
        DataValid,
        TransducerIndex,
        BatteryStrength,
        Invert,
        SecondaryTipSwitch,
        BarrelSwitch,
        Eraser,
        TabletPick,
        XTilt,
        YTilt,
        Azimuth,
        Altitude,
        Twist,
        Width,
        Height,
        Count
    };

    enum class SourceOutputKind : std::uint8_t
    {
        ContactCount,
        ContactCountMaximum,
        DeviceMode,
        DeviceIdentifier,
        PadType,
        LatencyMode,
        MechanicalForce,
        SurfaceSwitch,
        ButtonSwitch,
        DigitizerButton,
        DigitizerUsage,
        Count
    };

    struct ContactKey
    {
        std::uint32_t collection = 0;
        std::uint32_t component = 0;

        friend constexpr bool operator==(ContactKey, ContactKey) noexcept = default;
    };

    struct FieldState
    {
        BackendElementRef element{};
        Types::HidControlId identity{};
        FieldKind kind = FieldKind::TipSwitch;
        Types::ValueKind valueKind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        std::vector<Types::ComponentInfo> components{};
        Types::Value value{};
        Types::Timestamp timestamp{};
        bool known = false;
        bool suppressed = false;
    };

    struct OutputState
    {
        Types::ValueKind kind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        Types::Value lastValue{};
        bool registered = false;
        bool known = false;
    };

    struct ContactFieldValue
    {
        BackendElementRef element{};
        Types::Value value{};
        Types::Timestamp timestamp{};
        bool known = false;
    };

    struct ContactReportIdentifier
    {
        ContactKey key{};
        std::optional<std::uint64_t> identifier{};
    };

    struct SourceOutputState
    {
        BackendElementRef element{};
        Types::HidControlId identity{};
        SourceOutputKind kind = SourceOutputKind::ContactCount;
        OutputState output{};
        bool descriptorDirty = true;
        bool valueDirty = true;
    };

    struct ContactState
    {
        ContactKey key{};
        std::uint32_t displayIndex = 0;
        std::optional<std::uint64_t> identifier{}; ///< Runtime HID Contact Identifier for serialized contact reports.
        std::vector<ContactFieldValue> values{};   ///< Latest values kept separately for each reported contact.
        std::array<OutputState, static_cast<std::size_t>(OutputKind::Count)> outputs{};
        bool descriptorDirty = true;
        bool valueDirty = false;
    };

    struct SourceState
    {
        BackendSourceRef source{};
        std::vector<FieldState> fields{};
        std::vector<ContactState> contacts{};
        std::vector<SourceOutputState> outputs{};
        std::uint32_t nextContactIndex = 1;
        bool connected = true;
    };

    [[nodiscard]] std::optional<FieldKind> fieldKind(Types::HidControlId identity) noexcept;
    [[nodiscard]] bool isContactField(FieldKind kind) noexcept;
    [[nodiscard]] bool isDigitizerMarker(FieldKind kind) noexcept;
    [[nodiscard]] bool isSourceOutputField(FieldKind kind) noexcept;
    [[nodiscard]] bool hasContactMarker(const SourceState &source, ContactKey key) noexcept;
    [[nodiscard]] FieldState *selectField(SourceState &source, ContactKey key, FieldKind kind) noexcept;
    [[nodiscard]] const FieldState *selectField(const SourceState &source, ContactKey key, FieldKind kind) noexcept;
    [[nodiscard]] FieldState *findField(SourceState &source, BackendElementRef element) noexcept;
    [[nodiscard]] SourceOutputState *findSourceOutput(SourceState &source, BackendElementRef element) noexcept;
    [[nodiscard]] const SourceOutputState *findSourceOutput(const SourceState &source, BackendElementRef element) noexcept;
    [[nodiscard]] std::optional<SourceOutputKind> sourceOutputKind(FieldKind kind) noexcept;
    [[nodiscard]] const FieldState *fieldForOutput(const SourceState &source, const ContactState &contact, OutputKind output) noexcept;
    [[nodiscard]] bool hasDigitizerCollection(const SourceState &source, Types::HidControlId identity) noexcept;
    [[nodiscard]] bool sourceOutputApplies(const SourceState &source, const FieldState &field) noexcept;
    [[nodiscard]] bool hasDiscreteSourceValue(SourceOutputKind kind, Types::HidControlId identity) noexcept;
    [[nodiscard]] std::string contactKey(ContactKey key, std::uint32_t displayIndex, OutputKind output);
    [[nodiscard]] std::string contactName(std::uint32_t displayIndex, OutputKind output);
    [[nodiscard]] std::string_view outputLabel(OutputKind output) noexcept;
    [[nodiscard]] std::string sourceOutputKey(Types::HidControlId identity);
    [[nodiscard]] std::string sourceOutputLabel(SourceOutputKind output, Types::HidControlId identity);
    [[nodiscard]] std::vector<Types::ComponentInfo> outputComponents(
        const FieldState &field,
        bool preserveDiscreteValue = false,
        std::optional<Types::Unit> unitOverride = std::nullopt);

    class DigitizerDecoder final : public Decoder
    {
    public:
        [[nodiscard]] OperationResult processBatch(const DecoderBatchView &batch, DecoderWriter &writer) noexcept override;
        [[nodiscard]] OperationResult start() noexcept override;
        void stop() noexcept override;

    private:
        [[nodiscard]] SourceState *findSource(BackendSourceRef source) noexcept;
        [[nodiscard]] ContactState *findContact(SourceState &source, ContactKey key) noexcept;
        [[nodiscard]] ContactState *findContact(SourceState &source, ContactKey key, std::optional<std::uint64_t> identifier) noexcept;
        [[nodiscard]] ContactState *findOrCreateContact(SourceState &source, ContactKey key, std::optional<std::uint64_t> identifier);
        [[nodiscard]] OperationResult updateSources(std::span<const SourceChangeView> changes, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult updateElements(std::span<const ElementChangeView> changes, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult updateReports(std::span<const RawReportView> reports, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult updateObservations(
            std::span<const ObservationView> observations,
            DecoderWriter &writer,
            bool immediate,
            std::span<const BackendElementRef> reportElements = {});
        [[nodiscard]] OperationResult synchronizeContacts(DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult synchronizeContact(SourceState &source, ContactState &contact, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult synchronizeSourceMetadata(SourceState &source, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult removeSourceControls(SourceState &source, DecoderWriter &writer);
        [[nodiscard]] OperationResult publishContactValues(SourceState &source, ContactState &contact, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult publishSourceValues(SourceState &source, DecoderWriter &writer, bool immediate);

        std::vector<SourceState> sources_{};
        std::vector<ContactReportIdentifier> contactReportIdentifiers_{};
        std::vector<ObservationView> reportObservations_{};
        std::vector<BackendElementRef> reportElements_{};
    };
} // namespace GameWIP::Input::Extensions::Digitizer::Internal
