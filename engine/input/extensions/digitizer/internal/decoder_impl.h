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
        InRange,
        Confidence,
        ContactIdentifier,
        X,
        Y,
        Pressure,
        Width,
        Height,
        ScanTime,
        Count
    };

    enum class OutputKind : std::uint8_t
    {
        Active,
        InRange,
        Confidence,
        ContactIdentifier,
        Position,
        Pressure,
        Width,
        Height,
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

    struct ContactState
    {
        ContactKey key{};
        std::uint32_t displayIndex = 0;
        std::array<OutputState, static_cast<std::size_t>(OutputKind::Count)> outputs{};
        bool descriptorDirty = true;
        bool valueDirty = false;
    };

    struct SourceState
    {
        BackendSourceRef source{};
        std::vector<FieldState> fields{};
        std::vector<ContactState> contacts{};
        std::uint32_t nextContactIndex = 1;
        bool connected = true;
    };

    [[nodiscard]] std::optional<FieldKind> fieldKind(Types::HidControlId identity) noexcept;
    [[nodiscard]] bool isDigitizerMarker(FieldKind kind) noexcept;
    [[nodiscard]] FieldState *selectField(SourceState &source, ContactKey key, FieldKind kind) noexcept;
    [[nodiscard]] const FieldState *selectField(const SourceState &source, ContactKey key, FieldKind kind) noexcept;
    [[nodiscard]] std::string contactKey(ContactKey key, OutputKind output);
    [[nodiscard]] std::string contactName(std::uint32_t displayIndex, OutputKind output);
    [[nodiscard]] std::string_view outputLabel(OutputKind output) noexcept;

    class DigitizerDecoder final : public Decoder
    {
    public:
        [[nodiscard]] OperationResult processBatch(const DecoderBatchView &batch, DecoderWriter &writer) noexcept override;
        [[nodiscard]] OperationResult start() noexcept override;
        void stop() noexcept override;

    private:
        [[nodiscard]] SourceState *findSource(BackendSourceRef source) noexcept;
        [[nodiscard]] ContactState *findContact(SourceState &source, ContactKey key) noexcept;
        [[nodiscard]] FieldState *findField(SourceState &source, BackendElementRef element) noexcept;
        [[nodiscard]] OperationResult updateSources(std::span<const SourceChangeView> changes, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult updateElements(std::span<const ElementChangeView> changes, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult updateObservations(std::span<const ObservationView> observations);
        [[nodiscard]] OperationResult synchronizeContacts(DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult synchronizeContact(SourceState &source, ContactState &contact, DecoderWriter &writer, bool immediate);
        [[nodiscard]] OperationResult synchronizeSourceMetadata(SourceState &source, DecoderWriter &writer);
        [[nodiscard]] OperationResult removeSourceControls(SourceState &source, DecoderWriter &writer);
        [[nodiscard]] OperationResult publishContactValues(SourceState &source, ContactState &contact, DecoderWriter &writer, bool immediate);

        std::vector<SourceState> sources_{};
    };
} // namespace GameWIP::Input::Extensions::Digitizer::Internal
