/// @file decoder_impl.h
/// @brief Internal state and interface for generic HID control assignment.
#pragma once

#include "input/decoder.h"

#include <optional>
#include <span>
#include <vector>

namespace GameWIP::Input::Extensions::HidControls::Internal
{
    using OperationResult = GameWIP::Status::Types::Result<void>;

    struct SourceState
    {
        BackendSourceRef id{};
        Types::DeviceId logicalDevice{};
        bool reported = false;
    };

    struct ElementState
    {
        BackendElementRef id{};
        Types::ControlIdentity identity{};
        Types::ControlCategory categories = Types::ControlCategory::None;
        Types::ValueKind kind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        std::optional<Types::StandardId> publishedStandard{};
        std::optional<Types::StandardId> desiredStandard{};
        bool reported = false;
    };

    class HidControlsDecoder final : public Decoder
    {
    public:
        [[nodiscard]] OperationResult processBatch(const DecoderBatchView &batch, DecoderWriter &writer) noexcept override;
        [[nodiscard]] OperationResult start() noexcept override;
        void stop() noexcept override;

    private:
        void updateSources(std::span<const SourceChangeView> changes);
        void updateElements(std::span<const ElementChangeView> changes);
        [[nodiscard]] OperationResult reconcile(DecoderWriter &writer);

        std::vector<SourceState> sources_{};
        std::vector<ElementState> elements_{};
    };
} // namespace GameWIP::Input::Extensions::HidControls::Internal
