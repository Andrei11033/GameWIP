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

    void synchronizeAbsoluteControlStates(
        ProcessorState &state,
        std::span<const Input::Types::ElementState> elementStates,
        std::span<const Input::Types::ControlState> controlStates,
        bool force)
    {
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
                    auto found = std::find_if(
                        controlStates.begin(),
                        controlStates.end(),
                        [&control](const Input::Types::ControlState &candidate)
                        {
                            return candidate.device == control.ref.device && candidate.kind == control.valueKind &&
                                   candidate.reporting == control.reporting && Helpers::sameIdentity(candidate.identity, control.identity);
                        });
                    if(found == controlStates.end())
                    {
                        // Invalid logical snapshots may carry no value kind; still find them so stale action values are cleared.
                        found = std::find_if(
                            controlStates.begin(),
                            controlStates.end(),
                            [&control](const Input::Types::ControlState &candidate)
                            {
                                return candidate.device == control.ref.device && candidate.reporting == control.reporting &&
                                       candidate.validity != Input::Types::ValueValidity::Valid &&
                                       Helpers::sameIdentity(candidate.identity, control.identity);
                            });
                    }
                    if(found != controlStates.end())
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
                    const auto sourceState = std::find_if(
                        elementStates.begin(),
                        elementStates.end(),
                        [&control](const Input::Types::ElementState &candidate)
                        {
                            return candidate.id == control.ref.element;
                        });
                    if(sourceState != elementStates.end() && sourceState->reporting == Input::Types::ReportingMode::Absolute)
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
                control.armed = contextEffective && (button->previousKnown || event.cause == Input::Types::EventCause::Reported) &&
                                event.cause != Input::Types::EventCause::Resynchronized;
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
                control.armed = contextEffective && (previousKnown || event.cause == Input::Types::EventCause::Reported) &&
                                event.cause != Input::Types::EventCause::Resynchronized;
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

        const auto processBindingRoutes = [&state, &event, intervalContinuous, disconnect, disconnectedDevice](
                                              std::size_t bindingIndex,
                                              const std::vector<EventControlRoute> *routes,
                                              std::size_t routeBegin,
                                              std::size_t routeEnd)
        {
            BindingRuntime &binding = state.bindings[bindingIndex];
            const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
            const auto *chord = std::get_if<Types::Binding::Chord>(&info.definition.source);
            const bool chordBinding = chord != nullptr;
            const bool orderedChord = chord != nullptr && chord->orderPolicy == Types::Binding::ChordOrderPolicy::ListedOrder;
            const auto action = Helpers::actionIndex(*state.map, info.definition.actionKey);
            if(!action.has_value())
            {
                return;
            }
            const bool contextEffective = Helpers::actionContextEffective(state, *action);

            bool changed = false;
            const auto updateControl = [&](ResolvedControl &control)
            {
                if(disconnect)
                {
                    if(control.ref.device != disconnectedDevice)
                    {
                        return;
                    }
                    control.active = false;
                    control.thresholdActive = false;
                    control.armed = true;
                    control.valueKnown = false;
                    control.value = std::monostate{};
                    control.lastSequence = event.sequence;
                    changed = true;
                    return;
                }

                if(!matchesEvent(control, event))
                {
                    return;
                }

                const bool selectorWasActive = orderedChord && chordSelectorHeld(binding, control.selectorIndex);
                bool controlChanged = false;
                updateControlFromEvent(control, event, contextEffective && intervalContinuous, controlChanged);
                if(orderedChord)
                {
                    updateChordSelectorSequence(info, binding, control.selectorIndex, selectorWasActive, event.sequence);
                }
                changed |= controlChanged;
                if(controlChanged)
                {
                    if(chordBinding)
                    {
                        binding.chord.lastSequence = event.sequence;
                        binding.chord.triggerControl = control.ref;
                        binding.chord.triggerSelectorIndex = control.selectorIndex;
                    }
                    else if(BindingDeviceRuntime *device = deviceRuntime(binding, control.ref.device); device != nullptr)
                    {
                        device->lastSequence = event.sequence;
                        device->triggerControl = control.ref;
                    }
                }
            };

            if(routes == nullptr)
            {
                for(ResolvedControl &control : binding.controls)
                {
                    updateControl(control);
                }
            }
            else
            {
                for(std::size_t routeIndex = routeBegin; routeIndex < routeEnd; ++routeIndex)
                {
                    const EventControlRoute &route = (*routes)[routeIndex];
                    if(route.controlIndex < binding.controls.size())
                    {
                        updateControl(binding.controls[route.controlIndex]);
                    }
                }
            }

            if(disconnect && chordBinding && binding.chord.triggerControl.device == disconnectedDevice)
            {
                // Preserve the live trigger control so a held global chord can keep reporting gestures after disconnect.
                const ResolvedControl *replacement = nullptr;
                for(const ResolvedControl &control : binding.controls)
                {
                    if(!control.active || !control.armed || control.selectorIndex != binding.chord.triggerSelectorIndex)
                    {
                        continue;
                    }
                    if(replacement == nullptr || control.lastSequence > replacement->lastSequence)
                    {
                        replacement = &control;
                    }
                }
                if(replacement != nullptr)
                {
                    binding.chord.triggerControl = replacement->ref;
                }
            }

            if(disconnect && orderedChord)
            {
                if(binding.chordSelectorSequences.size() == chord->controls.size())
                {
                    // Clear order history only for selector groups with no remaining held control.
                    for(std::size_t selectorIndex = 0; selectorIndex < chord->controls.size(); ++selectorIndex)
                    {
                        if(!chordSelectorHeld(binding, selectorIndex))
                        {
                            binding.chordSelectorSequences[selectorIndex] = 0;
                        }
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
        };

        if(disconnect)
        {
            for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
            {
                processBindingRoutes(bindingIndex, nullptr, 0, 0);
            }
        }
        else
        {
            const std::vector<EventControlRoute> *routes = nullptr;
            if(const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data))
            {
                const auto found = state.routesByElement.find(element->id);
                if(found != state.routesByElement.end())
                {
                    routes = &found->second;
                }
            }
            else if(const auto *control = std::get_if<Input::Types::ControlEvent>(&event.data))
            {
                const auto found = state.routesByDevice.find(control->device);
                if(found != state.routesByDevice.end())
                {
                    routes = &found->second;
                }
            }
            else if(const auto *controlValue = std::get_if<Input::Types::ControlValueEvent>(&event.data))
            {
                const auto found = state.routesByDevice.find(controlValue->device);
                if(found != state.routesByDevice.end())
                {
                    routes = &found->second;
                }
            }

            if(routes != nullptr)
            {
                std::size_t routeBegin = 0;
                while(routeBegin < routes->size())
                {
                    const std::size_t bindingIndex = (*routes)[routeBegin].bindingIndex;
                    std::size_t routeEnd = routeBegin + 1U;
                    while(routeEnd < routes->size() && (*routes)[routeEnd].bindingIndex == bindingIndex)
                    {
                        ++routeEnd;
                    }
                    processBindingRoutes(bindingIndex, routes, routeBegin, routeEnd);
                    routeBegin = routeEnd;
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
        const auto routes = state.routesByElement.find(cause.control.element);
        if(routes == state.routesByElement.end())
        {
            return;
        }

        std::size_t routeBegin = 0;
        while(routeBegin < routes->second.size())
        {
            const std::size_t bindingIndex = routes->second[routeBegin].bindingIndex;
            std::size_t routeEnd = routeBegin + 1U;
            while(routeEnd < routes->second.size() && routes->second[routeEnd].bindingIndex == bindingIndex)
            {
                ++routeEnd;
            }

            const Types::Binding::Info &binding = state.profileState->bindings[bindingIndex];
            if(binding.enabled && state.bindings[bindingIndex].status == Types::Binding::Status::Ready &&
               std::holds_alternative<Types::Binding::Value>(binding.definition.source))
            {
                const auto action = Helpers::actionIndex(*state.map, binding.definition.actionKey);
                if(action.has_value())
                {
                    bool selected = false;
                    for(std::size_t routeIndex = routeBegin; routeIndex < routeEnd; ++routeIndex)
                    {
                        const EventControlRoute &route = routes->second[routeIndex];
                        if(route.controlIndex < state.bindings[bindingIndex].controls.size() &&
                           state.bindings[bindingIndex].controls[route.controlIndex].ref == cause.control)
                        {
                            selected = true;
                            break;
                        }
                    }
                    if(selected)
                    {
                        ValueCause bindingCause = cause;
                        bindingCause.binding = binding.id;
                        refreshAction(state, *action, &bindingCause);
                    }
                }
            }

            routeBegin = routeEnd;
        }
    }

} // namespace GameWIP::Action::Internal
