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

    [[nodiscard]] static bool chordRawActive(const Types::Binding::Chord &chord, const BindingRuntime &runtime) noexcept
    {
        const std::size_t count = chord.controls.size();
        if(count == 0 || count > 32)
        {
            return false;
        }

        std::uint32_t activeSelectors = 0;
        for(const ResolvedControl &control : runtime.controls)
        {
            if(control.active && control.armed && control.selectorIndex < count)
            {
                activeSelectors |= std::uint32_t{1} << control.selectorIndex;
            }
        }
        const std::uint32_t requiredSelectors = count == 32 ? ~std::uint32_t{0} : (std::uint32_t{1} << count) - std::uint32_t{1};
        if(activeSelectors != requiredSelectors)
        {
            return false;
        }

        if(chord.orderPolicy == Types::Binding::ChordOrderPolicy::ListedOrder)
        {
            if(runtime.chordSelectorSequences.size() != count)
            {
                return false;
            }
            std::uint64_t previousSequence = 0;
            for(std::size_t selectorIndex = 0; selectorIndex < count; ++selectorIndex)
            {
                const std::uint64_t sequence = runtime.chordSelectorSequences[selectorIndex];
                if(sequence == 0 || sequence <= previousSequence)
                {
                    return false;
                }
                previousSequence = sequence;
            }
        }
        return count != 0;
    }

    [[nodiscard]] bool chordSelectorHeld(const BindingRuntime &runtime, std::size_t selectorIndex) noexcept
    {
        return std::any_of(
            runtime.controls.begin(),
            runtime.controls.end(),
            [selectorIndex](const ResolvedControl &control)
            {
                return control.selectorIndex == selectorIndex && control.active;
            });
    }

    [[nodiscard]] static bool anyChordControlHeld(const BindingRuntime &runtime) noexcept
    {
        return std::any_of(
            runtime.controls.begin(),
            runtime.controls.end(),
            [](const ResolvedControl &control)
            {
                return control.active;
            });
    }

    void updateChordSelectorSequence(
        const Types::Binding::Info &info,
        BindingRuntime &binding,
        std::size_t selectorIndex,
        bool wasActive,
        std::uint64_t sequence) noexcept
    {
        const auto *chord = std::get_if<Types::Binding::Chord>(&info.definition.source);
        if(chord == nullptr || chord->orderPolicy != Types::Binding::ChordOrderPolicy::ListedOrder || selectorIndex >= chord->controls.size())
        {
            return;
        }

        if(binding.chordSelectorSequences.size() != chord->controls.size())
        {
            return;
        }

        const bool active = chordSelectorHeld(binding, selectorIndex);
        if(!active)
        {
            binding.chordSelectorSequences[selectorIndex] = 0;
        }
        else if(!wasActive && binding.chordSelectorSequences[selectorIndex] == 0)
        {
            binding.chordSelectorSequences[selectorIndex] = sequence;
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

    static void setGestureActive(
        ProcessorState &state,
        std::size_t actionPosition,
        const Types::Binding::Info &info,
        BindingGestureRuntime &gestureState,
        bool active,
        std::uint64_t sequence,
        bool emitTrigger,
        Types::Binding::TriggerKind trigger,
        Types::Binding::ControlRef control)
    {
        if(gestureState.active == active)
        {
            return;
        }

        gestureState.active = active;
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
        BindingGestureRuntime &gestureState,
        std::size_t actionPosition,
        std::uint64_t sequence,
        bool emitTrigger,
        std::optional<Input::Types::DeviceId> sourceDevice = std::nullopt)
    {
        const Types::Binding::Gesture value = Helpers::gesture(info.definition.source);
        const Types::Binding::ControlRef pendingTriggerControl = gestureState.triggerControl;
        gestureState.pressSeconds = 0.0F;
        gestureState.gestureSeconds = 0.0F;
        gestureState.repeatSeconds = 0.0F;
        const auto *repeat = std::get_if<Types::Binding::Repeat>(&value);
        gestureState.repeatDelayDone = repeat != nullptr && repeat->initialDelay.count() == 0.0F;
        gestureState.holdTriggered = false;
        gestureState.triggerControl = {};

        if(!sourceDevice.has_value() && pendingTriggerControl.isValid())
        {
            gestureState.triggerControl = pendingTriggerControl;
        }
        else
        {
            std::uint64_t latestControlSequence = 0;
            for(const ResolvedControl &control : binding.controls)
            {
                if(!control.active)
                {
                    continue;
                }

                if(sourceDevice.has_value())
                {
                    if(control.ref.device == *sourceDevice)
                    {
                        gestureState.triggerControl = control.ref;
                        break;
                    }
                    continue;
                }

                if(control.lastSequence >= latestControlSequence)
                {
                    gestureState.triggerControl = control.ref;
                    latestControlSequence = control.lastSequence;
                }
            }
        }
        if(!sourceDevice.has_value() && gestureState.triggerControl.isValid())
        {
            const auto triggerControl = std::find_if(
                binding.controls.begin(),
                binding.controls.end(),
                [&gestureState](const ResolvedControl &control)
                {
                    return control.ref == gestureState.triggerControl;
                });
            if(triggerControl != binding.controls.end())
            {
                if(std::get_if<Types::Binding::Chord>(&info.definition.source) != nullptr)
                {
                    static_cast<BindingChordRuntime &>(gestureState).triggerSelectorIndex = triggerControl->selectorIndex;
                }
            }
        }

        if(std::holds_alternative<Types::Binding::Press>(value))
        {
            setGestureActive(
                state,
                actionPosition,
                info,
                gestureState,
                true,
                sequence,
                emitTrigger,
                Types::Binding::TriggerKind::Press,
                gestureState.triggerControl);
        }
        else if(std::holds_alternative<Types::Binding::Repeat>(value))
        {
            setGestureActive(
                state,
                actionPosition,
                info,
                gestureState,
                true,
                sequence,
                false,
                Types::Binding::TriggerKind::Repeat,
                gestureState.triggerControl);
            if(emitTrigger)
            {
                emitTriggered(state, actionPosition, info.id, Types::Binding::TriggerKind::Repeat, gestureState.triggerControl, sequence, true);
            }
        }
    }

    static void endGesture(
        ProcessorState &state,
        const Types::Binding::Info &info,
        BindingGestureRuntime &gestureState,
        std::size_t actionPosition,
        std::uint64_t sequence,
        bool emitTrigger)
    {
        const Types::Binding::Gesture value = Helpers::gesture(info.definition.source);
        if(std::holds_alternative<Types::Binding::Press>(value) || std::holds_alternative<Types::Binding::Hold>(value) ||
           std::holds_alternative<Types::Binding::Repeat>(value))
        {
            setGestureActive(
                state,
                actionPosition,
                info,
                gestureState,
                false,
                sequence,
                false,
                Types::Binding::TriggerKind::Release,
                gestureState.triggerControl);
        }
        else if(std::holds_alternative<Types::Binding::Release>(value) && emitTrigger)
        {
            emitTriggered(state, actionPosition, info.id, Types::Binding::TriggerKind::Release, gestureState.triggerControl, sequence, false);
        }
        else if(const auto *tap = std::get_if<Types::Binding::Tap>(&value); tap != nullptr)
        {
            if(!emitTrigger)
            {
                gestureState.tapCount = 0;
            }
            else if(gestureState.pressSeconds <= tap->maximumDuration.count())
            {
                if(gestureState.tapCount < tap->count)
                {
                    ++gestureState.tapCount;
                }
                gestureState.tapGapSeconds = 0.0F;
                if(gestureState.tapCount == tap->count)
                {
                    emitTriggered(state, actionPosition, info.id, Types::Binding::TriggerKind::Tap, gestureState.triggerControl, sequence, true);
                    gestureState.tapCount = 0;
                }
            }
            else
            {
                gestureState.tapCount = 0;
            }
        }

        gestureState.pressSeconds = 0.0F;
        gestureState.gestureSeconds = 0.0F;
        gestureState.repeatSeconds = 0.0F;
        gestureState.repeatDelayDone = false;
        gestureState.holdTriggered = false;
        gestureState.triggerControl = {};
    }

    static void updateChordShadows(ProcessorState &state)
    {
        // Independent chords never shadow one another.
        if(state.map->definition.chordResolution != Types::Binding::ChordResolution::MostSpecific)
        {
            for(BindingRuntime &binding : state.bindings)
            {
                binding.chord.shadowed = false;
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
                bindingRuntime.chord.shadowed = false;
                continue;
            }

            if(bindingRuntime.chord.shadowed)
            {
                if(!anyChordControlHeld(bindingRuntime))
                {
                    bindingRuntime.chord.shadowed = false;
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
                if(otherChord != nullptr && Helpers::isStrictChordSubset(*chord, *otherChord) && state.bindings[otherIndex].chord.candidateActive)
                {
                    bindingRuntime.chord.shadowed = true;
                    break;
                }
            }
        }
    }

    void updateBindingTransitions(ProcessorState &state, std::uint64_t sequence, bool emitTrigger)
    {
        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            BindingRuntime &binding = state.bindings[bindingIndex];
            const auto *chord = std::get_if<Types::Binding::Chord>(&state.profileState->bindings[bindingIndex].definition.source);
            binding.chord.candidateActive = chord != nullptr && binding.status == Types::Binding::Status::Ready && chordRawActive(*chord, binding);
        }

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

            if(const auto *chord = std::get_if<Types::Binding::Chord>(&info.definition.source); chord != nullptr)
            {
                BindingChordRuntime &runtime = binding.chord;
                const bool enabled = info.enabled && binding.status == Types::Binding::Status::Ready && contextEffective;
                const bool nextRaw = enabled && !runtime.shadowed && runtime.candidateActive;
                if(runtime.rawActive == nextRaw)
                {
                    continue;
                }

                const bool previous = runtime.rawActive;
                runtime.rawActive = nextRaw;
                if(nextRaw)
                {
                    beginGesture(state, info, binding, runtime, *action, runtime.lastSequence != 0 ? runtime.lastSequence : sequence, emitTrigger);
                }
                else
                {
                    const bool shadowEnded = runtime.shadowed;
                    endGesture(
                        state,
                        info,
                        runtime,
                        *action,
                        runtime.lastSequence != 0 ? runtime.lastSequence : sequence,
                        emitTrigger && !shadowEnded && previous);
                }
                continue;
            }

            for(BindingDeviceRuntime &device : binding.devices)
            {
                const bool enabled = info.enabled && binding.status == Types::Binding::Status::Ready && contextEffective;
                const bool nextRaw = enabled && bindingRawActive(info.definition, binding, device.device);
                if(device.rawActive == nextRaw)
                {
                    continue;
                }

                const bool previous = device.rawActive;
                device.rawActive = nextRaw;
                if(nextRaw)
                {
                    beginGesture(
                        state,
                        info,
                        binding,
                        device,
                        *action,
                        device.lastSequence != 0 ? device.lastSequence : sequence,
                        emitTrigger,
                        device.device);
                }
                else
                {
                    endGesture(state, info, device, *action, device.lastSequence != 0 ? device.lastSequence : sequence, emitTrigger && previous);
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
            const auto advance = [&](BindingGestureRuntime &gestureState)
            {
                // Expire a pending multi-tap sequence while the control is released.
                if(const auto *tap = std::get_if<Types::Binding::Tap>(&gesture);
                   tap != nullptr && gestureState.tapCount != 0 && !gestureState.rawActive)
                {
                    gestureState.tapGapSeconds += elapsed;
                    if(gestureState.tapGapSeconds > tap->maximumGap.count())
                    {
                        gestureState.tapCount = 0;
                    }
                }
                if(!gestureState.rawActive)
                {
                    return;
                }

                gestureState.pressSeconds += elapsed;
                gestureState.gestureSeconds += elapsed;

                // Trigger timed holds and repeats while the raw binding remains active.
                if(const auto *hold = std::get_if<Types::Binding::Hold>(&gesture);
                   hold != nullptr && !gestureState.holdTriggered && gestureState.gestureSeconds >= hold->duration.count())
                {
                    gestureState.holdTriggered = true;
                    setGestureActive(
                        state,
                        *action,
                        info,
                        gestureState,
                        true,
                        gestureState.lastSequence,
                        true,
                        Types::Binding::TriggerKind::Hold,
                        gestureState.triggerControl);
                }
                else if(const auto *repeat = std::get_if<Types::Binding::Repeat>(&gesture); repeat != nullptr)
                {
                    if(!gestureState.repeatDelayDone && gestureState.gestureSeconds >= repeat->initialDelay.count())
                    {
                        gestureState.repeatDelayDone = true;
                        gestureState.repeatSeconds = 0.0F;
                        emitTriggered(
                            state,
                            *action,
                            info.id,
                            Types::Binding::TriggerKind::Repeat,
                            gestureState.triggerControl,
                            gestureState.lastSequence,
                            true);
                    }
                    else if(gestureState.repeatDelayDone)
                    {
                        gestureState.repeatSeconds += elapsed;
                        if(gestureState.repeatSeconds >= repeat->interval.count())
                        {
                            gestureState.repeatSeconds = 0.0F;
                            emitTriggered(
                                state,
                                *action,
                                info.id,
                                Types::Binding::TriggerKind::Repeat,
                                gestureState.triggerControl,
                                gestureState.lastSequence,
                                true);
                        }
                    }
                }
            };

            if(std::holds_alternative<Types::Binding::Chord>(info.definition.source))
            {
                advance(binding.chord);
            }
            else
            {
                for(BindingDeviceRuntime &device : binding.devices)
                {
                    advance(device);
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
            binding.chord = {};
            std::fill(binding.chordSelectorSequences.begin(), binding.chordSelectorSequences.end(), 0);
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
