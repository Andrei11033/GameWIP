/// @file processor_helpers.h
/// @brief Private operations shared by Action processor implementation files.
#pragma once

#include "action/internal/action_state.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace GameWIP::Action::Internal
{
    // Value callback source
    struct ValueCause
    {
        // Binding and control identity
        Types::Binding::Id binding{};
        Types::Binding::ControlRef control{};

        // Reported Input change
        Input::Types::ReportingMode reporting = Input::Types::ReportingMode::Absolute;
        Input::Types::Value inputValue{};
        Input::Types::Value previousInputValue{};
        bool inputPreviousKnown = false;
    };

    // Descriptor resolution
    void resolveBindings(ProcessorState &state, std::span<const Input::Types::DeviceInfo> devices, std::uint64_t revision);
    [[nodiscard]] BindingDeviceRuntime *deviceRuntime(BindingRuntime &binding, Input::Types::DeviceId device) noexcept;
    [[nodiscard]] const BindingDeviceRuntime *deviceRuntime(const BindingRuntime &binding, Input::Types::DeviceId device) noexcept;

    // State and numeric mapping
    [[nodiscard]] std::optional<std::size_t> actionIndex(const ProcessorState &state, std::string_view key) noexcept;
    [[nodiscard]] std::optional<std::size_t> contextIndex(const ProcessorState &state, std::string_view key) noexcept;
    [[nodiscard]] std::optional<float> processNumericComponent(
        const Input::Types::Value &value,
        std::uint8_t component,
        const Types::Binding::ValueSettings &settings) noexcept;
    void refreshAction(ProcessorState &state, std::size_t actionPosition, const ValueCause *cause = nullptr);
    void refreshAllActions(ProcessorState &state);

    // Frame and context processing
    void updateThresholds(const Types::Binding::Info &info, BindingRuntime &binding, bool contextEffective, Input::Types::EventCause cause);
    void emitTriggered(
        ProcessorState &state,
        std::size_t actionIndex,
        Types::Binding::Id binding,
        Types::Binding::TriggerKind trigger,
        Types::Binding::ControlRef control,
        std::uint64_t sequence,
        bool active);
    void updateBindingTransitions(ProcessorState &state, std::uint64_t sequence, bool emitTrigger);
    void advanceGestures(ProcessorState &state, float elapsed);
    void processInputEvent(
        ProcessorState &state,
        const Input::Types::Event &event,
        std::span<const Input::Types::DeviceInfo> devices,
        bool emitTrigger);
    void updateEffectiveContexts(ProcessorState &state);
} // namespace GameWIP::Action::Internal
