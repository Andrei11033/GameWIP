/// @file processor_input_events.cpp
/// @brief Processes Input events and text bindings.
#include "action/internal/processor_helpers.h"

#include "action/internal/helpers/action_helpers.h"
#include "input/query.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <variant>

namespace GameWIP::Action::Internal
{
    // ------------------------------------------------------------
    // Control matching and state updates
    // ------------------------------------------------------------

    [[nodiscard]] bool matchesEvent(const ResolvedControl &control, const Input::Types::Event &event) noexcept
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

    void updateControlFromEvent(ResolvedControl &control, const Input::Types::Event &event, bool contextEffective, bool &controlChanged)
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
            control.active = button->active;
            if(!button->active)
            {
                control.armed = true;
            }
            else if(!wasActive)
            {
                control.armed = contextEffective && event.cause != Input::Types::EventCause::Resynchronized;
            }
            control.lastSequence = event.sequence;
            controlChanged = wasActive != control.active;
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

    [[nodiscard]] bool isTextEvent(Input::Types::EventKind kind) noexcept
    {
        return kind == Input::Types::EventKind::TextCommitted || kind == Input::Types::EventKind::CompositionStarted ||
               kind == Input::Types::EventKind::CompositionUpdated || kind == Input::Types::EventKind::CompositionFinished;
    }

    // ------------------------------------------------------------
    // Text binding events
    // ------------------------------------------------------------

    void processTextEvent(ProcessorState &state, const Input::Types::Event &event)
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
            const auto context = contextIndex(state, binding.definition.contextKey);
            const auto action = actionIndex(state, binding.definition.actionKey);
            if(textBinding == nullptr || !context.has_value() || !action.has_value() || !state.contexts[*context].effective ||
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

    [[nodiscard]] bool eventDisconnectsDevice(const Input::Types::Event &event, Input::Types::DeviceId &device) noexcept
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
            const auto context = contextIndex(state, info.definition.contextKey);
            const bool contextEffective = context.has_value() && state.contexts[*context].effective;
            const auto action = actionIndex(state, info.definition.actionKey);
            if(!action.has_value())
            {
                continue;
            }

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

                bool controlChanged = false;
                updateControlFromEvent(control, event, contextEffective && intervalContinuous, controlChanged);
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

            if(changed)
            {
                updateThresholds(
                    info,
                    binding,
                    contextEffective && intervalContinuous,
                    intervalContinuous ? event.cause : Input::Types::EventCause::Resynchronized);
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
            const auto action = actionIndex(state, binding.definition.actionKey);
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
