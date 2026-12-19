/// @file input_events.cpp
/// @brief Processes Input events and text bindings.
#include "action/internal/processor_helpers.h"

#include "action/internal/helpers/action_helpers.h"
#include "input/query.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <variant>

namespace GameWIP::Action::Internal
{
    // ------------------------------------------------------------
    // Control matching and state updates
    // ------------------------------------------------------------

    [[nodiscard]] static bool matchesEvent(const ResolvedControl &control, const Input::Types::Event &event) noexcept
    {
        if(const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data); element != nullptr)
        {
            return control.ref.element == element->id;
        }
        if(const auto *button = std::get_if<Input::Types::ControlEvent>(&event.data); button != nullptr)
        {
            return control.ref.device == button->device && Helpers::sameIdentity(control.identity, button->identity);
        }
        if(const auto *value = std::get_if<Input::Types::ControlValueEvent>(&event.data); value != nullptr)
        {
            return control.ref.device == value->device && Helpers::sameIdentity(control.identity, value->identity);
        }
        return false;
    }

    // ------------------------------------------------------------
    // Absolute state resynchronization
    // ------------------------------------------------------------

    void synchronizeAbsoluteControlStates(ProcessorState &state, const Input::Types::Frame &frame, bool force)
    {
        const std::span<const Input::Types::ControlState> aggregateStates = frame.controlStates();

        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            BindingRuntime &binding = state.bindings[bindingIndex];
            const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
            if(!info.enabled || binding.status != Types::Binding::Status::Ready)
            {
                continue;
            }

            bool thresholdNeedsResynchronization = false;
            for(ResolvedControl &control : binding.controls)
            {
                if(control.reporting != Input::Types::ReportingMode::Absolute || (control.valueKnown && !force))
                {
                    continue;
                }

                // Prefer Input's logical state; source states are an opt-in fallback for unidentified controls.
                const Input::Types::ControlState *aggregate = nullptr;
                if(control.identity.isValid())
                {
                    const auto found = std::find_if(
                        aggregateStates.begin(),
                        aggregateStates.end(),
                        [&control](const Input::Types::ControlState &candidate)
                        {
                            return candidate.device == control.ref.device && candidate.kind == control.valueKind &&
                                   candidate.reporting == control.reporting && Helpers::sameIdentity(candidate.identity, control.identity);
                        });
                    if(found != aggregateStates.end())
                    {
                        aggregate = &*found;
                    }
                }

                const Input::Types::Value *currentValue = nullptr;
                Input::Types::ValueValidity validity = Input::Types::ValueValidity::Unknown;
                if(aggregate != nullptr)
                {
                    currentValue = &aggregate->value;
                    validity = aggregate->validity;
                }
                else if(!control.identity.isValid())
                {
                    const Input::Types::ElementState *sourceState = frame.state(control.ref.element);
                    if(sourceState != nullptr && sourceState->reporting == Input::Types::ReportingMode::Absolute)
                    {
                        currentValue = &sourceState->value;
                        validity = sourceState->validity;
                    }
                }

                if(currentValue == nullptr)
                {
                    continue;
                }

                thresholdNeedsResynchronization |= std::holds_alternative<Types::Binding::Threshold>(info.definition.source);
                if(validity != Input::Types::ValueValidity::Valid)
                {
                    control.active = false;
                    control.thresholdActive = false;
                    control.armed = true;
                    control.valueKnown = false;
                    control.value = std::monostate{};
                    continue;
                }

                const bool hadKnownState = control.valueKnown;
                control.reporting = Input::Types::ReportingMode::Absolute;
                control.valueKnown = true;
                control.value = *currentValue;

                if(control.valueKind == Input::Types::ValueKind::Boolean)
                {
                    const bool *active = std::get_if<bool>(currentValue);
                    if(active == nullptr)
                    {
                        control.active = false;
                        control.valueKnown = false;
                        control.value = std::monostate{};
                        control.armed = true;
                        continue;
                    }

                    control.active = *active;
                    if(!hadKnownState)
                    {
                        control.armed = true;
                    }
                }
            }

            if(thresholdNeedsResynchronization)
            {
                updateThresholds(info, binding, false, Input::Types::EventCause::Resynchronized);
            }
        }
    }

    static void updateControlFromEvent(ResolvedControl &control, const Input::Types::Event &event, bool contextEffective, bool &controlChanged)
    {
        controlChanged = false;
        const bool invalidated =
            event.kind == Input::Types::EventKind::ElementInvalidated || event.kind == Input::Types::EventKind::ControlInvalidated;
        if(invalidated)
        {
            control.active = false;
            control.thresholdActive = false;
            control.armed = true;
            control.valueKnown = false;
            control.value = std::monostate{};
            control.lastSequence = event.sequence;
            controlChanged = true;
            return;
        }

        if(const auto *button = std::get_if<Input::Types::ControlEvent>(&event.data); button != nullptr)
        {
            const bool wasActive = control.active;
            const bool wasKnown = control.valueKnown;
            const Input::Types::Value previousValue = control.value;
            control.active = button->active;
            control.reporting = Input::Types::ReportingMode::Absolute;
            control.valueKnown = true;
            control.value = button->active;
            if(!button->active)
            {
                control.armed = true;
            }
            else if(!wasActive)
            {
                control.armed = contextEffective && button->previousKnown && event.cause != Input::Types::EventCause::Resynchronized;
            }
            control.lastSequence = event.sequence;
            controlChanged = wasActive != control.active || !wasKnown || previousValue != control.value;
            return;
        }

        const Input::Types::Value *value = nullptr;
        Input::Types::ReportingMode reporting = control.reporting;
        bool validityKnown = true;
        bool previousKnown = true;
        if(const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data); element != nullptr)
        {
            value = &element->value;
            previousKnown = element->previousKnown;
        }
        else if(const auto *logical = std::get_if<Input::Types::ControlValueEvent>(&event.data); logical != nullptr)
        {
            value = &logical->value;
            reporting = logical->reporting;
            previousKnown = logical->previousKnown;
            validityKnown = logical->validity == Input::Types::ValueValidity::Valid;
        }
        if(value == nullptr)
        {
            return;
        }

        const bool wasKnown = control.valueKnown;
        const Input::Types::Value previousValue = control.value;
        control.reporting = reporting;
        control.valueKnown = validityKnown;
        if(validityKnown)
        {
            control.value = *value;
        }
        else
        {
            control.value = std::monostate{};
        }

        if(const bool *buttonValue = std::get_if<bool>(&control.value); buttonValue != nullptr)
        {
            const bool wasActive = control.active;
            control.active = *buttonValue;
            if(!control.active)
            {
                control.armed = true;
            }
            else if(!wasActive)
            {
                control.armed = contextEffective && previousKnown && event.cause != Input::Types::EventCause::Resynchronized;
            }
            controlChanged |= wasActive != control.active;
        }
        else if(validityKnown && !wasKnown && reporting == Input::Types::ReportingMode::Absolute && !previousKnown)
        {
            // An initial absolute sample has no known edge to trigger a threshold.
            control.armed = false;
        }

        control.lastSequence = event.sequence;
        controlChanged |= wasKnown != control.valueKnown || (control.valueKnown && previousValue != control.value);
    }

    [[nodiscard]] static bool isTextEvent(Input::Types::EventKind kind) noexcept
    {
        return kind == Input::Types::EventKind::TextCommitted || kind == Input::Types::EventKind::CompositionStarted ||
               kind == Input::Types::EventKind::CompositionUpdated || kind == Input::Types::EventKind::CompositionFinished;
    }

    // ------------------------------------------------------------
    // Text binding events
    // ------------------------------------------------------------

    static void processTextEvent(ProcessorState &state, const Input::Types::Event &event)
    {
        if(!isTextEvent(event.kind))
        {
            return;
        }
        const auto *text = std::get_if<Input::Types::TextEvent>(&event.data);
        if(text == nullptr)
        {
            return;
        }

        for(const Types::Binding::Info &binding : state.profileState->bindings)
        {
            if(!binding.enabled)
            {
                continue;
            }
            const auto *textBinding = std::get_if<Types::Binding::Text>(&binding.definition.source);
            const auto action = Helpers::actionIndex(*state.map, binding.definition.actionKey);
            if(textBinding == nullptr || !action.has_value() || !Helpers::actionContextEffective(state, *action) ||
               (textBinding->surface.has_value() && *textBinding->surface != text->surface))
            {
                continue;
            }

            const ActionDefinition &definition = state.map->definition.actions[*action];
            if(definition.callbacks.onText != nullptr)
            {
                definition.callbacks
                    .onText(definition.callbacks.userData, Types::ActionId{static_cast<std::uint32_t>(*action + 1)}, binding.id, *text);
            }
            emitTriggered(state, *action, binding.id, Types::Binding::TriggerKind::Text, {}, event.sequence, true);
        }
    }

    // ------------------------------------------------------------
    // Control event dispatch
    // ------------------------------------------------------------

    [[nodiscard]] static bool eventDisconnectsDevice(const Input::Types::Event &event, Input::Types::DeviceId &device) noexcept
    {
        if(event.kind != Input::Types::EventKind::DeviceDisconnected)
        {
            return false;
        }
        const auto *payload = std::get_if<Input::Types::DeviceEvent>(&event.data);
        if(payload == nullptr)
        {
            return false;
        }
        device = payload->id;
        return true;
    }

    void processInputEvent(
        ProcessorState &state,
        const Input::Types::Event &event,
        std::span<const Input::Types::DeviceInfo> descriptors,
        bool intervalContinuous)
    {
        processTextEvent(state, event);

        // Clear resolved controls when their device disconnects.
        Input::Types::DeviceId disconnectedDevice{};
        const bool disconnect = eventDisconnectsDevice(event, disconnectedDevice);
        if(!disconnect && !std::holds_alternative<Input::Types::ElementEvent>(event.data) &&
           !std::holds_alternative<Input::Types::ControlEvent>(event.data) && !std::holds_alternative<Input::Types::ControlValueEvent>(event.data))
        {
            return;
        }

        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            BindingRuntime &binding = state.bindings[bindingIndex];
            const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
            const auto *chord = std::get_if<Types::Binding::Chord>(&info.definition.source);
            const bool orderedChord = chord != nullptr && chord->orderPolicy == Types::Binding::ChordOrderPolicy::ListedOrder;
            const auto action = Helpers::actionIndex(*state.map, info.definition.actionKey);
            if(!action.has_value())
            {
                continue;
            }
            const bool contextEffective = Helpers::actionContextEffective(state, *action);

            bool changed = false;
            for(ResolvedControl &control : binding.controls)
            {
                if(disconnect)
                {
                    if(control.ref.device != disconnectedDevice)
                    {
                        continue;
                    }
                    control.active = false;
                    control.thresholdActive = false;
                    control.armed = true;
                    control.valueKnown = false;
                    control.value = std::monostate{};
                    control.lastSequence = event.sequence;
                    changed = true;
                    continue;
                }

                if(!matchesEvent(control, event))
                {
                    continue;
                }

                const bool selectorWasActive = orderedChord && chordSelectorHeld(binding, control.ref.device, control.selectorIndex);
                bool controlChanged = false;
                updateControlFromEvent(control, event, contextEffective && intervalContinuous, controlChanged);
                if(orderedChord)
                {
                    updateChordSelectorSequence(info, binding, control.ref.device, control.selectorIndex, selectorWasActive, event.sequence);
                }
                changed |= controlChanged;
                if(controlChanged)
                {
                    if(BindingDeviceRuntime *device = deviceRuntime(binding, control.ref.device); device != nullptr)
                    {
                        device->lastSequence = event.sequence;
                        device->triggerControl = control.ref;
                    }
                }
            }

            if(disconnect && orderedChord)
            {
                if(ChordOrderDeviceRuntime *orderState = chordOrderDeviceRuntime(binding, disconnectedDevice); orderState != nullptr)
                {
                    std::fill(orderState->selectorSequences.begin(), orderState->selectorSequences.end(), 0);
                }
            }

            if(changed)
            {
                updateThresholds(
                    info,
                    binding,
                    contextEffective && intervalContinuous,
                    intervalContinuous ? event.cause : Input::Types::EventCause::Resynchronized);

                // Raw Value actions also expose aggregate Boolean control transitions.
                if(const auto *button = std::get_if<Input::Types::ControlEvent>(&event.data);
                   button != nullptr && event.kind == Input::Types::EventKind::ControlChanged &&
                   state.map->definition.actions[*action].kind == Types::ActionKind::Value)
                {
                    const auto control = std::find_if(
                        binding.controls.begin(),
                        binding.controls.end(),
                        [&event](const ResolvedControl &candidate)
                        {
                            return matchesEvent(candidate, event);
                        });
                    if(control != binding.controls.end())
                    {
                        const ValueCause cause{
                            .binding = info.id,
                            .control = control->ref,
                            .reporting = Input::Types::ReportingMode::Absolute,
                            .inputValue = button->active,
                            .previousInputValue = button->previousActive,
                            .inputPreviousKnown = true,
                        };
                        refreshAction(state, *action, &cause);
                    }
                }
            }
        }

        // Recompute binding edges after all matching controls are updated.
        updateBindingTransitions(state, event.sequence, event.cause != Input::Types::EventCause::Resynchronized && !disconnect);

        if(disconnect || event.kind == Input::Types::EventKind::ElementInvalidated || event.kind == Input::Types::EventKind::ControlInvalidated)
        {
            refreshAllActions(state);
            return;
        }

        // Publish continuous binding changes after the corresponding Input event.
        Input::Types::DeviceId eventDevice{};
        const Input::Types::ElementInfo *element = Helpers::findEventElement(event, descriptors, eventDevice);
        if(element == nullptr)
        {
            return;
        }

        const Input::Types::Value *reportedValue = nullptr;
        const Input::Types::Value *previousValue = nullptr;
        bool previousKnown = false;
        Input::Types::ReportingMode reporting = element->reporting;
        if(const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data); elementEvent != nullptr)
        {
            reportedValue = &elementEvent->value;
            previousValue = &elementEvent->previousValue;
            previousKnown = elementEvent->previousKnown;
        }
        else if(const auto *valueEvent = std::get_if<Input::Types::ControlValueEvent>(&event.data); valueEvent != nullptr)
        {
            reportedValue = &valueEvent->value;
            previousValue = &valueEvent->previousValue;
            previousKnown = valueEvent->previousKnown;
            reporting = valueEvent->reporting;
        }
        if(reportedValue == nullptr)
        {
            return;
        }

        const ValueCause cause{
            .control = {.device = eventDevice, .element = element->id, .identity = element->identity},
            .reporting = reporting,
            .inputValue = *reportedValue,
            .previousInputValue = previousValue == nullptr ? Input::Types::Value{} : *previousValue,
            .inputPreviousKnown = previousKnown,
        };

        // Notify only value bindings that selected this control.
        for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
        {
            const Types::Binding::Info &binding = state.profileState->bindings[bindingIndex];
            if(!binding.enabled || state.bindings[bindingIndex].status != Types::Binding::Status::Ready ||
               !std::holds_alternative<Types::Binding::Value>(binding.definition.source))
            {
                continue;
            }
            const auto action = Helpers::actionIndex(*state.map, binding.definition.actionKey);
            if(!action.has_value())
            {
                continue;
            }

            const bool isSelected = std::any_of(
                state.bindings[bindingIndex].controls.begin(),
                state.bindings[bindingIndex].controls.end(),
                [&cause](const ResolvedControl &control)
                {
                    return control.ref == cause.control;
                });
            if(!isSelected)
            {
                continue;
            }

            ValueCause bindingCause = cause;
            bindingCause.binding = binding.id;
            refreshAction(state, *action, &bindingCause);
        }
    }

} // namespace GameWIP::Action::Internal
