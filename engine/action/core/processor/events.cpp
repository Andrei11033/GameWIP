/// @file events.cpp
/// @brief Evaluates input events, gestures, and context transitions.
#include "action/internal/processor_helpers.h"

#include "action/internal/helpers/action_helpers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <variant>

namespace GameWIP::Action::Internal
{
    // ------------------------------------------------------------
    // Trigger and control transitions
    // ------------------------------------------------------------

    [[nodiscard]] static bool thresholdEnter(const Types::Binding::AxisThreshold &threshold, float value) noexcept
    {
        switch(threshold.condition)
        {
        case Types::Binding::AxisCondition::Above:
            return value >= threshold.activationHigh;
        case Types::Binding::AxisCondition::Below:
            return value <= threshold.activationLow;
        case Types::Binding::AxisCondition::WithinRange:
            return value >= threshold.activationLow && value <= threshold.activationHigh;
        case Types::Binding::AxisCondition::OutsideRange:
            return value < threshold.activationLow || value > threshold.activationHigh;
        }
        return false;
    }

    [[nodiscard]] static bool thresholdRemain(const Types::Binding::AxisThreshold &threshold, float value) noexcept
    {
        switch(threshold.condition)
        {
        case Types::Binding::AxisCondition::Above:
            return value > threshold.releaseHigh;
        case Types::Binding::AxisCondition::Below:
            return value < threshold.releaseLow;
        case Types::Binding::AxisCondition::WithinRange:
            return value >= threshold.releaseLow && value <= threshold.releaseHigh;
        case Types::Binding::AxisCondition::OutsideRange:
            return value < threshold.releaseLow || value > threshold.releaseHigh;
        }
        return false;
    }

    [[nodiscard]] static bool thresholdReleased(const Types::Binding::AxisThreshold &threshold, float value) noexcept
    {
        return !thresholdRemain(threshold, value);
    }

    [[nodiscard]] static bool bindingRawActive(
        const Types::Binding::Definition &definition,
        const BindingRuntime &runtime,
        Input::Types::DeviceId device)
    {
        if(const auto *chord = std::get_if<Types::Binding::Chord>(&definition.source); chord != nullptr)
        {
            const std::size_t count = chord->controls.size();
            if(chord->orderPolicy == Types::Binding::ChordOrderPolicy::ListedOrder)
            {
                const ChordOrderDeviceRuntime *orderState = chordOrderDeviceRuntime(runtime, device);
                if(orderState == nullptr || orderState->selectorSequences.size() != count)
                {
                    return false;
                }

                std::uint64_t previousSequence = 0;
                for(std::size_t selectorIndex = 0; selectorIndex < count; ++selectorIndex)
                {
                    const bool groupActive = std::any_of(
                        runtime.controls.begin(),
                        runtime.controls.end(),
                        [device, selectorIndex](const ResolvedControl &control)
                        {
                            return control.ref.device == device && control.selectorIndex == selectorIndex && control.active && control.armed;
                        });
                    const std::uint64_t sequence = orderState->selectorSequences[selectorIndex];
                    if(!groupActive || sequence == 0 || sequence <= previousSequence)
                    {
                        return false;
                    }
                    previousSequence = sequence;
                }

                return count != 0;
            }

            for(std::size_t selectorIndex = 0; selectorIndex < count; ++selectorIndex)
            {
                const bool groupActive = std::any_of(
                    runtime.controls.begin(),
                    runtime.controls.end(),
                    [device, selectorIndex](const ResolvedControl &control)
                    {
                        return control.ref.device == device && control.selectorIndex == selectorIndex && control.active && control.armed;
                    });
                if(!groupActive)
                {
                    return false;
                }
            }
            return count != 0;
        }

        if(std::holds_alternative<Types::Binding::Threshold>(definition.source))
        {
            return std::any_of(
                runtime.controls.begin(),
                runtime.controls.end(),
                [device](const ResolvedControl &control)
                {
                    return control.ref.device == device && control.thresholdActive && control.armed;
                });
        }

        return false;
    }

    [[nodiscard]] bool chordSelectorHeld(const BindingRuntime &runtime, Input::Types::DeviceId device, std::size_t selectorIndex) noexcept
    {
        return std::any_of(
            runtime.controls.begin(),
            runtime.controls.end(),
            [device, selectorIndex](const ResolvedControl &control)
            {
                return control.ref.device == device && control.selectorIndex == selectorIndex && control.active;
            });
    }

    [[nodiscard]] static bool anyChordControlHeld(
        const Types::Binding::Chord &chord,
        const BindingRuntime &runtime,
        Input::Types::DeviceId device) noexcept
    {
        for(std::size_t selectorIndex = 0; selectorIndex < chord.controls.size(); ++selectorIndex)
        {
            if(chordSelectorHeld(runtime, device, selectorIndex))
            {
                return true;
            }
        }
        return false;
    }

    void updateChordSelectorSequence(
        const Types::Binding::Info &info,
        BindingRuntime &binding,
        Input::Types::DeviceId device,
        std::size_t selectorIndex,
        bool wasActive,
        std::uint64_t sequence) noexcept
    {
        const auto *chord = std::get_if<Types::Binding::Chord>(&info.definition.source);
        if(chord == nullptr || chord->orderPolicy != Types::Binding::ChordOrderPolicy::ListedOrder || selectorIndex >= chord->controls.size())
        {
            return;
        }

        ChordOrderDeviceRuntime *orderState = chordOrderDeviceRuntime(binding, device);
        if(orderState == nullptr || orderState->selectorSequences.size() != chord->controls.size())
        {
            return;
        }

        const bool active = chordSelectorHeld(binding, device, selectorIndex);
        if(!active)
        {
            orderState->selectorSequences[selectorIndex] = 0;
        }
        else if(!wasActive && orderState->selectorSequences[selectorIndex] == 0)
        {
            orderState->selectorSequences[selectorIndex] = sequence;
        }
    }

    void emitTriggered(
        ProcessorState &state,
        std::size_t actionIndex,
        Types::Binding::Id binding,
        Types::Binding::TriggerKind trigger,
        Types::Binding::ControlRef control,
        std::uint64_t sequence,
        bool active)
    {
        const ActionDefinition &action = state.map->definition.actions[actionIndex];
        if(action.callbacks.onTriggered == nullptr)
        {
            return;
        }

        action.callbacks.onTriggered(
            action.callbacks.userData,
            Types::Binding::TriggerEvent{
                .action = Types::ActionId{static_cast<std::uint32_t>(actionIndex + 1)},
                .binding = binding,
                .trigger = trigger,
                .control = control,
                .inputSequence = sequence,
                .active = active,
            });
    }

    static void setDeviceActive(
        ProcessorState &state,
        std::size_t actionPosition,
        const Types::Binding::Info &info,
        BindingDeviceRuntime &device,
        bool active,
        std::uint64_t sequence,
        bool emitTrigger,
        Types::Binding::TriggerKind trigger,
        Types::Binding::ControlRef control)
    {
        if(device.active == active)
        {
            return;
        }

        device.active = active;
        if(emitTrigger)
        {
            emitTriggered(state, actionPosition, info.id, trigger, control, sequence, active);
        }
        refreshAction(state, actionPosition);
    }

    static void beginGesture(
        ProcessorState &state,
        const Types::Binding::Info &info,
        BindingRuntime &binding,
        BindingDeviceRuntime &device,
        std::size_t actionPosition,
        std::uint64_t sequence,
        bool emitTrigger)
    {
        const Types::Binding::Gesture value = Helpers::gesture(info.definition.source);
        device.pressSeconds = 0.0F;
        device.gestureSeconds = 0.0F;
        device.repeatSeconds = 0.0F;
        const auto *repeat = std::get_if<Types::Binding::Repeat>(&value);
        device.repeatDelayDone = repeat != nullptr && repeat->initialDelay.count() == 0.0F;
        device.holdTriggered = false;
        device.triggerControl = {};

        for(const ResolvedControl &control : binding.controls)
        {
            if(control.ref.device == device.device && control.active)
            {
                device.triggerControl = control.ref;
                break;
            }
        }

        if(std::holds_alternative<Types::Binding::Press>(value))
        {
            setDeviceActive(
                state,
                actionPosition,
                info,
                device,
                true,
                sequence,
                emitTrigger,
                Types::Binding::TriggerKind::Press,
                device.triggerControl);
        }
        else if(std::holds_alternative<Types::Binding::Repeat>(value))
        {
            setDeviceActive(state, actionPosition, info, device, true, sequence, false, Types::Binding::TriggerKind::Repeat, device.triggerControl);
            if(emitTrigger)
            {
                emitTriggered(state, actionPosition, info.id, Types::Binding::TriggerKind::Repeat, device.triggerControl, sequence, true);
            }
        }
    }

    static void endGesture(
        ProcessorState &state,
        const Types::Binding::Info &info,
        BindingDeviceRuntime &device,
        std::size_t actionPosition,
        std::uint64_t sequence,
        bool emitTrigger)
    {
        const Types::Binding::Gesture value = Helpers::gesture(info.definition.source);
        if(std::holds_alternative<Types::Binding::Press>(value) || std::holds_alternative<Types::Binding::Hold>(value) ||
           std::holds_alternative<Types::Binding::Repeat>(value))
        {
            setDeviceActive(state, actionPosition, info, device, false, sequence, false, Types::Binding::TriggerKind::Release, device.triggerControl);
        }
        else if(std::holds_alternative<Types::Binding::Release>(value) && emitTrigger)
        {
            emitTriggered(state, actionPosition, info.id, Types::Binding::TriggerKind::Release, device.triggerControl, sequence, false);
        }
        else if(const auto *tap = std::get_if<Types::Binding::Tap>(&value); tap != nullptr)
        {
            if(device.pressSeconds <= tap->maximumDuration.count())
            {
                if(device.tapCount < tap->count)
                {
                    ++device.tapCount;
                }
                device.tapGapSeconds = 0.0F;
                if(device.tapCount == tap->count)
                {
                    if(emitTrigger)
                    {
                        emitTriggered(state, actionPosition, info.id, Types::Binding::TriggerKind::Tap, device.triggerControl, sequence, true);
                    }
                    device.tapCount = 0;
                }
            }
            else
            {
                device.tapCount = 0;
            }
        }

        device.pressSeconds = 0.0F;
        device.gestureSeconds = 0.0F;
        device.repeatSeconds = 0.0F;
        device.repeatDelayDone = false;
        device.holdTriggered = false;
        device.triggerControl = {};
    }

    static void updateChordShadows(ProcessorState &state)
    {
        // Independent chords never shadow one another.
        if(state.map->definition.chordResolution != Types::Binding::ChordResolution::MostSpecific)
        {
            for(BindingRuntime &binding : state.bindings)
            {
                for(BindingDeviceRuntime &device : binding.devices)
                {
                    device.shadowed = false;
                }
            }
            return;
        }

        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            BindingRuntime &bindingRuntime = state.bindings[bindingIndex];
            const Types::Binding::Info &bindingInfo = state.profileState->bindings[bindingIndex];
            const auto *chord = std::get_if<Types::Binding::Chord>(&bindingInfo.definition.source);
            const auto action = Helpers::actionIndex(*state.map, bindingInfo.definition.actionKey);
            if(chord == nullptr || !bindingInfo.enabled || bindingRuntime.status != Types::Binding::Status::Ready || !action.has_value() ||
               !Helpers::actionContextEffective(state, *action))
            {
                for(BindingDeviceRuntime &device : bindingRuntime.devices)
                {
                    device.shadowed = false;
                }
                continue;
            }

            for(BindingDeviceRuntime &deviceState : bindingRuntime.devices)
            {
                if(deviceState.shadowed)
                {
                    if(!anyChordControlHeld(*chord, bindingRuntime, deviceState.device))
                    {
                        deviceState.shadowed = false;
                    }
                    else
                    {
                        continue;
                    }
                }

                for(std::size_t otherIndex = 0; otherIndex < state.bindings.size(); ++otherIndex)
                {
                    if(otherIndex == bindingIndex)
                    {
                        continue;
                    }

                    const Types::Binding::Info &otherInfo = state.profileState->bindings[otherIndex];
                    const auto otherAction = Helpers::actionIndex(*state.map, otherInfo.definition.actionKey);
                    if(!otherInfo.enabled || !otherAction.has_value() || !Helpers::actionsShareEffectiveContext(state, *action, *otherAction) ||
                       state.bindings[otherIndex].status != Types::Binding::Status::Ready)
                    {
                        continue;
                    }
                    const auto *otherChord = std::get_if<Types::Binding::Chord>(&otherInfo.definition.source);
                    if(otherChord == nullptr || !Helpers::isStrictChordSubset(*chord, *otherChord))
                    {
                        continue;
                    }

                    BindingRuntime &otherRuntime = state.bindings[otherIndex];
                    const BindingDeviceRuntime *otherDevice = deviceRuntime(otherRuntime, deviceState.device);
                    if(otherRuntime.status == Types::Binding::Status::Ready && otherDevice != nullptr &&
                       bindingRawActive(otherInfo.definition, otherRuntime, deviceState.device))
                    {
                        deviceState.shadowed = true;
                        break;
                    }
                }
            }
        }
    }

    void updateBindingTransitions(ProcessorState &state, std::uint64_t sequence, bool emitTrigger)
    {
        // Resolve chord precedence before producing gesture edges.
        updateChordShadows(state);

        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            BindingRuntime &binding = state.bindings[bindingIndex];
            const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
            const auto action = Helpers::actionIndex(*state.map, info.definition.actionKey);
            if(!action.has_value())
            {
                continue;
            }
            const bool contextEffective = Helpers::actionContextEffective(state, *action);

            for(BindingDeviceRuntime &device : binding.devices)
            {
                const bool enabled = info.enabled && binding.status == Types::Binding::Status::Ready && contextEffective;
                const bool nextRaw = enabled && !device.shadowed && bindingRawActive(info.definition, binding, device.device);
                if(device.rawActive == nextRaw)
                {
                    continue;
                }

                const bool previous = device.rawActive;
                device.rawActive = nextRaw;
                if(nextRaw)
                {
                    beginGesture(state, info, binding, device, *action, device.lastSequence != 0 ? device.lastSequence : sequence, emitTrigger);
                }
                else
                {
                    const bool shadowEnded = device.shadowed;
                    endGesture(
                        state,
                        info,
                        device,
                        *action,
                        device.lastSequence != 0 ? device.lastSequence : sequence,
                        emitTrigger && !shadowEnded && previous);
                }
            }
        }
    }

    void updateThresholds(const Types::Binding::Info &info, BindingRuntime &binding, bool contextEffective, Input::Types::EventCause cause)
    {
        const auto *thresholdBinding = std::get_if<Types::Binding::Threshold>(&info.definition.source);
        if(thresholdBinding == nullptr)
        {
            return;
        }

        for(ResolvedControl &control : binding.controls)
        {
            // Unknown samples cannot create an axis threshold edge.
            if(!control.valueKnown)
            {
                control.thresholdActive = false;
                control.armed = true;
                continue;
            }

            const std::optional<float> sample =
                processNumericComponent(control.value, thresholdBinding->threshold.component, thresholdBinding->settings);
            if(!sample.has_value())
            {
                control.thresholdActive = false;
                continue;
            }

            const bool shouldSuppress = !contextEffective || cause == Input::Types::EventCause::Resynchronized;
            if(shouldSuppress)
            {
                control.thresholdActive = false;
                control.armed = !thresholdEnter(thresholdBinding->threshold, *sample);
                continue;
            }

            if(!control.armed)
            {
                if(thresholdReleased(thresholdBinding->threshold, *sample))
                {
                    control.armed = true;
                }
                control.thresholdActive = false;
                continue;
            }

            control.thresholdActive = control.thresholdActive ? thresholdRemain(thresholdBinding->threshold, *sample)
                                                              : thresholdEnter(thresholdBinding->threshold, *sample);
        }
    }

    // ------------------------------------------------------------
    // Timed gestures and context transitions
    // ------------------------------------------------------------

    void advanceGestures(ProcessorState &state, float elapsed)
    {
        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            BindingRuntime &binding = state.bindings[bindingIndex];
            const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
            const auto action = Helpers::actionIndex(*state.map, info.definition.actionKey);
            if(!info.enabled || binding.status != Types::Binding::Status::Ready || !action.has_value() ||
               !Helpers::actionContextEffective(state, *action))
            {
                continue;
            }

            const Types::Binding::Gesture gesture = Helpers::gesture(info.definition.source);
            for(BindingDeviceRuntime &device : binding.devices)
            {
                // Expire a pending multi-tap sequence while the control is released.
                if(const auto *tap = std::get_if<Types::Binding::Tap>(&gesture); tap != nullptr && device.tapCount != 0 && !device.rawActive)
                {
                    device.tapGapSeconds += elapsed;
                    if(device.tapGapSeconds > tap->maximumGap.count())
                    {
                        device.tapCount = 0;
                    }
                }
                if(!device.rawActive)
                {
                    continue;
                }

                device.pressSeconds += elapsed;
                device.gestureSeconds += elapsed;

                // Trigger timed holds and repeats while the raw binding remains active.
                if(const auto *hold = std::get_if<Types::Binding::Hold>(&gesture);
                   hold != nullptr && !device.holdTriggered && device.gestureSeconds >= hold->duration.count())
                {
                    device.holdTriggered = true;
                    setDeviceActive(
                        state,
                        *action,
                        info,
                        device,
                        true,
                        device.lastSequence,
                        true,
                        Types::Binding::TriggerKind::Hold,
                        device.triggerControl);
                }
                else if(const auto *repeat = std::get_if<Types::Binding::Repeat>(&gesture); repeat != nullptr)
                {
                    if(!device.repeatDelayDone && device.gestureSeconds >= repeat->initialDelay.count())
                    {
                        device.repeatDelayDone = true;
                        device.repeatSeconds = 0.0F;
                        emitTriggered(state, *action, info.id, Types::Binding::TriggerKind::Repeat, device.triggerControl, device.lastSequence, true);
                    }
                    else if(device.repeatDelayDone)
                    {
                        device.repeatSeconds += elapsed;
                        if(device.repeatSeconds >= repeat->interval.count())
                        {
                            device.repeatSeconds = 0.0F;
                            emitTriggered(
                                state,
                                *action,
                                info.id,
                                Types::Binding::TriggerKind::Repeat,
                                device.triggerControl,
                                device.lastSequence,
                                true);
                        }
                    }
                }
            }
        }
    }

    static void resetActionBindings(ProcessorState &state, std::size_t actionIndex)
    {
        const ActionDefinition &action = state.map->definition.actions[actionIndex];
        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
            if(info.definition.actionKey != action.key)
            {
                continue;
            }

            BindingRuntime &binding = state.bindings[bindingIndex];
            for(ResolvedControl &control : binding.controls)
            {
                if(control.active || control.thresholdActive)
                {
                    control.armed = false;
                }
                control.thresholdActive = false;
            }

            for(BindingDeviceRuntime &device : binding.devices)
            {
                device.rawActive = false;
                device.shadowed = false;
                device.holdTriggered = false;
                device.repeatDelayDone = false;
                device.pressSeconds = 0.0F;
                device.gestureSeconds = 0.0F;
                device.repeatSeconds = 0.0F;
                device.tapGapSeconds = 0.0F;
                device.tapCount = 0;
                device.triggerControl = {};
                if(device.active)
                {
                    device.active = false;
                }
            }
        }
        refreshAction(state, actionIndex);
    }

    void updateEffectiveContexts(ProcessorState &state)
    {
        const auto &definitions = state.map->definition.contexts;
        std::optional<std::size_t> exclusive{};
        for(std::size_t index = 0; index < definitions.size(); ++index)
        {
            if(!state.contexts[index].active || definitions[index].mode != Types::ContextMode::Exclusive)
            {
                continue;
            }

            if(!exclusive.has_value() || definitions[index].priority > definitions[*exclusive].priority ||
               (definitions[index].priority == definitions[*exclusive].priority &&
                state.contexts[index].activationOrder > state.contexts[*exclusive].activationOrder))
            {
                exclusive = index;
            }
        }

        for(std::size_t index = 0; index < definitions.size(); ++index)
        {
            const bool active = state.contexts[index].active;
            state.contexts[index].wasEffective = state.contexts[index].effective;
            state.contexts[index].effective =
                active &&
                (!exclusive.has_value() || index == *exclusive ||
                 (definitions[index].mode == Types::ContextMode::Overlay && definitions[index].priority >= definitions[*exclusive].priority));
        }

        // Release actions only when their final effective context is lost.
        for(std::size_t action = 0; action < state.map->actionContexts.size(); ++action)
        {
            bool wasEffective = false;
            for(const Types::ContextId context : state.map->actionContexts[action])
            {
                if(context.isValid() && context.value <= state.contexts.size())
                {
                    wasEffective |= state.contexts[context.value - 1].wasEffective;
                }
            }
            if(wasEffective && !Helpers::actionContextEffective(state, action))
            {
                resetActionBindings(state, action);
            }
        }
    }
} // namespace GameWIP::Action::Internal
