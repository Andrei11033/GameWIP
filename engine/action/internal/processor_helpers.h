/// @file processor_helpers.h
/// @brief Private operations shared by Action processor implementation files.
#pragma once

#include "action/internal/action_state.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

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
    [[nodiscard]] ChordOrderDeviceRuntime *chordOrderDeviceRuntime(BindingRuntime &binding, Input::Types::DeviceId device) noexcept;
    [[nodiscard]] const ChordOrderDeviceRuntime *chordOrderDeviceRuntime(const BindingRuntime &binding, Input::Types::DeviceId device) noexcept;

    // State and numeric mapping
    [[nodiscard]] std::optional<float> processNumericComponent(
        const Input::Types::Value &value,
        std::uint8_t component,
        const Types::Binding::ValueSettings &settings) noexcept;
    void refreshAction(ProcessorState &state, std::size_t actionPosition, const ValueCause *cause = nullptr);
    void refreshAllActions(ProcessorState &state);

    // Frame and context processing
    void synchronizeAbsoluteControlStates(
        ProcessorState &state,
        std::span<const Input::Types::ElementState> elementStates,
        std::span<const Input::Types::ControlState> controlStates,
        bool force);
    void updateThresholds(const Types::Binding::Info &info, BindingRuntime &binding, bool contextEffective, Input::Types::EventCause cause);
    void emitTriggered(
        ProcessorState &state,
        std::size_t actionIndex,
        Types::Binding::Id binding,
        Types::Binding::TriggerKind trigger,
        Types::Binding::ControlRef control,
        std::uint64_t sequence,
        bool active);
    [[nodiscard]] bool chordSelectorHeld(const BindingRuntime &runtime, Input::Types::DeviceId device, std::size_t selectorIndex) noexcept;
    void updateChordSelectorSequence(
        const Types::Binding::Info &info,
        BindingRuntime &binding,
        Input::Types::DeviceId device,
        std::size_t selectorIndex,
        bool wasActive,
        std::uint64_t sequence) noexcept;
    void updateBindingTransitions(ProcessorState &state, std::uint64_t sequence, bool emitTrigger);
    void advanceGestures(ProcessorState &state, float elapsed);
    void processInputEvent(
        ProcessorState &state,
        const Input::Types::Event &event,
        std::span<const Input::Types::DeviceInfo> descriptors,
        bool intervalContinuous);
    void updateEffectiveContexts(ProcessorState &state);
} // namespace GameWIP::Action::Internal
