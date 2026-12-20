/// @file binding_resolution.cpp
/// @brief Resolves bindings against current Input descriptors.
#include "action/internal/processor_helpers.h"

#include "action/internal/helpers/action_helpers.h"
#include "input/query.h"

#include <algorithm>
#include <optional>
#include <span>
#include <vector>

namespace GameWIP::Action::Internal
{
    // ------------------------------------------------------------
    // Selector matching and binding resolution
    // ------------------------------------------------------------

    [[nodiscard]] static bool numericKind(Input::Types::ValueKind kind) noexcept
    {
        return kind > Input::Types::ValueKind::Boolean && kind <= Input::Types::ValueKind::Spatial;
    }

    [[nodiscard]] static bool sourceAcceptsElement(
        const Types::Binding::Source &source,
        const ActionDefinition &action,
        const Input::Types::ElementInfo &element) noexcept
    {
        if(std::holds_alternative<Types::Binding::Chord>(source))
        {
            return element.kind == Input::Types::ValueKind::Boolean;
        }
        if(std::holds_alternative<Types::Binding::Threshold>(source))
        {
            return numericKind(element.kind) && element.reporting == Input::Types::ReportingMode::Absolute;
        }
        if(std::holds_alternative<Types::Binding::Value>(source))
        {
            return action.kind == Types::ActionKind::Value || numericKind(element.kind);
        }
        return false;
    }

    [[nodiscard]] static std::size_t addDeviceRuntime(
        BindingRuntime &binding,
        Input::Types::DeviceId id,
        std::span<const BindingDeviceRuntime> previousDevices,
        bool preserveState)
    {
        const auto existing = std::find_if(
            binding.devices.begin(),
            binding.devices.end(),
            [id](const BindingDeviceRuntime &candidate)
            {
                return candidate.device == id;
            });
        if(existing != binding.devices.end())
        {
            return static_cast<std::size_t>(existing - binding.devices.begin());
        }

        const auto previous = std::find_if(
            previousDevices.begin(),
            previousDevices.end(),
            [id](const BindingDeviceRuntime &candidate)
            {
                return candidate.device == id;
            });
        binding.devices.push_back(preserveState && previous != previousDevices.end() ? *previous : BindingDeviceRuntime{.device = id});
        return binding.devices.size() - 1;
    }

    [[nodiscard]] static bool selectorNeedsStrongDeviceIdentity(const Types::Binding::DeviceSelector &selector) noexcept
    {
        return selector.singleDevice || selector.persistentKey.has_value();
    }

    [[nodiscard]] static bool hasStrongDeviceIdentity(const Input::Types::DeviceInfo &device) noexcept
    {
        return device.identityConfidence >= Input::Types::IdentityConfidence::ConnectionPath && !device.persistentKey.empty();
    }

    [[nodiscard]] static bool hasStrongControlIdentity(const Input::Types::ElementInfo &element) noexcept
    {
        return !element.persistentKey.empty() || element.identity.isValid();
    }

    [[nodiscard]] static bool sameLogicalControl(
        const Input::Types::ControlIdentity &identity,
        Input::Types::ReportingMode reporting,
        const Input::Types::ElementInfo &candidate) noexcept
    {
        return reporting == candidate.reporting && Helpers::sameIdentity(identity, candidate.identity);
    }

    [[nodiscard]] static bool alreadyResolved(
        const BindingRuntime &runtime,
        std::uint32_t selectorIndex,
        Input::Types::DeviceId device,
        const Input::Types::ElementInfo &element) noexcept
    {
        return std::any_of(
            runtime.controls.begin(),
            runtime.controls.end(),
            [selectorIndex, device, &element](const ResolvedControl &control)
            {
                return control.selectorIndex == selectorIndex && control.ref.device == device &&
                       sameLogicalControl(control.identity, control.reporting, element);
            });
    }

    static void resolveBinding(
        const Types::Binding::Info &info,
        BindingRuntime &runtime,
        const MapState &map,
        std::span<const Input::Types::DeviceInfo> devices)
    {
        const bool preserveState = runtime.resolved && runtime.status == Types::Binding::Status::Ready;
        std::vector<ResolvedControl> previousControls = std::move(runtime.controls);
        std::vector<BindingDeviceRuntime> previousDevices = std::move(runtime.devices);
        runtime.id = info.id;
        runtime.resolved = false;

        if(!info.enabled)
        {
            runtime.chordOrderDevices.clear();
            runtime.status = Types::Binding::Status::Disabled;
            runtime.resolved = true;
            return;
        }
        if(std::holds_alternative<Types::Binding::Text>(info.definition.source))
        {
            runtime.chordOrderDevices.clear();
            runtime.status = Types::Binding::Status::Ready;
            runtime.resolved = true;
            return;
        }

        const auto actionIndex = Helpers::actionIndex(map, info.definition.actionKey);
        if(!actionIndex.has_value())
        {
            runtime.status = Types::Binding::Status::ControlUnavailable;
            runtime.resolved = true;
            return;
        }
        const ActionDefinition &action = map.definition.actions[*actionIndex];
        const std::size_t selectorCount = Helpers::selectorCount(info.definition.source);
        bool anyDeviceMatched = false;
        bool anySelectorWeak = false;
        bool anySelectorAmbiguous = false;
        bool unscopedGenericSelector = false;
        bool everySelectorMatched = selectorCount != 0;

        // Resolve each selector against the current connected descriptors.
        for(std::size_t selectorIndex = 0; selectorIndex < selectorCount; ++selectorIndex)
        {
            const Types::Binding::ControlSelector *selector = Helpers::selectorAt(info.definition.source, selectorIndex);
            if(selector == nullptr)
            {
                everySelectorMatched = false;
                continue;
            }

            std::size_t matchingDevices = 0;
            for(const Input::Types::DeviceInfo &device : devices)
            {
                matchingDevices +=
                    static_cast<std::size_t>(device.connected && Input::Query::matches(device, Helpers::inputSelector(selector->device)));
            }
            anyDeviceMatched |= matchingDevices != 0;

            if(selector->element.standard.has_value() && Input::Types::isGenericStandardId(*selector->element.standard) &&
               !selector->device.persistentKey.has_value())
            {
                unscopedGenericSelector |= matchingDevices != 0;
                everySelectorMatched = false;
                continue;
            }

            if(selector->device.singleDevice && matchingDevices > 1)
            {
                anySelectorAmbiguous = true;
                everySelectorMatched = false;
                continue;
            }

            std::size_t selectorMatches = 0;
            for(const Input::Types::DeviceInfo &device : devices)
            {
                if(!device.connected || !Input::Query::matches(device, Helpers::inputSelector(selector->device)))
                {
                    continue;
                }

                std::size_t elementMatches = 0;
                for(auto element = device.elements.begin(); element != device.elements.end(); ++element)
                {
                    if(!Helpers::matches(device, *element, *selector) || !sourceAcceptsElement(info.definition.source, action, *element))
                    {
                        continue;
                    }

                    const bool duplicate = std::any_of(
                        device.elements.begin(),
                        element,
                        [&device, selector, &action, &info, &element](const Input::Types::ElementInfo &prior)
                        {
                            return Helpers::matches(device, prior, *selector) && sourceAcceptsElement(info.definition.source, action, prior) &&
                                   sameLogicalControl(prior.identity, prior.reporting, *element);
                        });
                    if(!duplicate)
                    {
                        ++elementMatches;
                    }
                }

                if(elementMatches == 0)
                {
                    continue;
                }
                if(selector->element.singleControl && elementMatches > 1)
                {
                    anySelectorAmbiguous = true;
                    continue;
                }
                if(selectorNeedsStrongDeviceIdentity(selector->device) && !hasStrongDeviceIdentity(device))
                {
                    anySelectorWeak = true;
                    continue;
                }

                std::size_t inserted = 0;
                for(const Input::Types::ElementInfo &element : device.elements)
                {
                    if(!Helpers::matches(device, element, *selector) || !sourceAcceptsElement(info.definition.source, action, element))
                    {
                        continue;
                    }
                    if(alreadyResolved(runtime, static_cast<std::uint32_t>(selectorIndex), device.id, element))
                    {
                        continue;
                    }
                    if(selector->element.singleControl && !hasStrongControlIdentity(element))
                    {
                        anySelectorWeak = true;
                        continue;
                    }

                    ResolvedControl resolvedControl{
                        .selectorIndex = static_cast<std::uint32_t>(selectorIndex),
                        .ref = {.device = device.id, .element = element.id, .identity = element.identity},
                        .identity = element.identity,
                        .valueKind = element.kind,
                        .reporting = element.reporting,
                    };
                    if(preserveState)
                    {
                        const auto previous = std::find_if(
                            previousControls.begin(),
                            previousControls.end(),
                            [&resolvedControl](const ResolvedControl &candidate)
                            {
                                return candidate.selectorIndex == resolvedControl.selectorIndex && candidate.ref == resolvedControl.ref &&
                                       candidate.valueKind == resolvedControl.valueKind && candidate.reporting == resolvedControl.reporting;
                            });
                        if(previous != previousControls.end())
                        {
                            resolvedControl.value = previous->value;
                            resolvedControl.valueKnown = previous->valueKnown;
                            resolvedControl.active = previous->active;
                            resolvedControl.armed = previous->armed;
                            resolvedControl.thresholdActive = previous->thresholdActive;
                            resolvedControl.lastSequence = previous->lastSequence;
                        }
                    }

                    runtime.controls.push_back(resolvedControl);
                    static_cast<void>(addDeviceRuntime(runtime, device.id, previousDevices, preserveState));
                    ++inserted;
                }
                if(inserted != 0)
                {
                    ++selectorMatches;
                }
            }

            if(selectorMatches == 0)
            {
                everySelectorMatched = false;
            }
        }

        runtime.status = Types::Binding::Status::Ready;
        if(selectorCount != 0)
        {
            if(anySelectorAmbiguous)
            {
                runtime.status = Types::Binding::Status::Ambiguous;
            }
            else if(unscopedGenericSelector || (runtime.controls.empty() && anySelectorWeak))
            {
                runtime.status = Types::Binding::Status::WeakIdentity;
            }
            else if(!everySelectorMatched)
            {
                runtime.status = anyDeviceMatched ? Types::Binding::Status::ControlUnavailable : Types::Binding::Status::DeviceUnavailable;
            }
        }

        // A chord cannot use the same physical control for separate selectors.
        if(runtime.status == Types::Binding::Status::Ready && std::holds_alternative<Types::Binding::Chord>(info.definition.source))
        {
            for(std::size_t first = 0; first < runtime.controls.size(); ++first)
            {
                for(std::size_t second = first + 1; second < runtime.controls.size(); ++second)
                {
                    if(runtime.controls[first].selectorIndex != runtime.controls[second].selectorIndex &&
                       runtime.controls[first].ref == runtime.controls[second].ref)
                    {
                        runtime.status = Types::Binding::Status::Ambiguous;
                        runtime.controls.clear();
                        runtime.devices.clear();
                        runtime.chordOrderDevices.clear();
                        runtime.resolved = true;
                        return;
                    }
                }
            }

            // Keep only devices that resolve every chord member.
            const auto completeOnDevice = [&runtime, selectorCount](Input::Types::DeviceId device)
            {
                for(std::size_t selectorIndex = 0; selectorIndex < selectorCount; ++selectorIndex)
                {
                    const bool found = std::any_of(
                        runtime.controls.begin(),
                        runtime.controls.end(),
                        [device, selectorIndex](const ResolvedControl &control)
                        {
                            return control.ref.device == device && control.selectorIndex == selectorIndex;
                        });
                    if(!found)
                    {
                        return false;
                    }
                }
                return true;
            };

            auto device = runtime.devices.begin();
            while(device != runtime.devices.end())
            {
                if(completeOnDevice(device->device))
                {
                    ++device;
                    continue;
                }

                const Input::Types::DeviceId incompleteDevice = device->device;
                std::erase_if(
                    runtime.controls,
                    [incompleteDevice](const ResolvedControl &control)
                    {
                        return control.ref.device == incompleteDevice;
                    });
                device = runtime.devices.erase(device);
            }

            runtime.status = runtime.devices.empty() ? Types::Binding::Status::ControlUnavailable : Types::Binding::Status::Ready;
            if(runtime.status != Types::Binding::Status::Ready)
            {
                runtime.controls.clear();
                runtime.devices.clear();
                runtime.chordOrderDevices.clear();
            }
            else if(
                const auto *chord = std::get_if<Types::Binding::Chord>(&info.definition.source);
                chord != nullptr && chord->orderPolicy == Types::Binding::ChordOrderPolicy::ListedOrder)
            {
                std::erase_if(
                    runtime.chordOrderDevices,
                    [&runtime](const ChordOrderDeviceRuntime &orderState)
                    {
                        return deviceRuntime(runtime, orderState.device) == nullptr;
                    });
                for(const BindingDeviceRuntime &deviceState : runtime.devices)
                {
                    ChordOrderDeviceRuntime *orderState = chordOrderDeviceRuntime(runtime, deviceState.device);
                    if(orderState == nullptr)
                    {
                        runtime.chordOrderDevices.push_back({.device = deviceState.device});
                        orderState = &runtime.chordOrderDevices.back();
                    }
                    if(orderState->selectorSequences.size() != selectorCount)
                    {
                        orderState->selectorSequences.assign(selectorCount, 0);
                    }

                    // Drop order history for selectors with no held match after re-resolution.
                    for(std::size_t selectorIndex = 0; selectorIndex < selectorCount; ++selectorIndex)
                    {
                        if(!chordSelectorHeld(runtime, deviceState.device, selectorIndex))
                        {
                            orderState->selectorSequences[selectorIndex] = 0;
                        }
                    }
                }
            }
            else
            {
                runtime.chordOrderDevices.clear();
            }
            runtime.resolved = true;
            return;
        }

        if(runtime.status != Types::Binding::Status::Ready)
        {
            runtime.controls.clear();
            runtime.devices.clear();
        }
        runtime.chordOrderDevices.clear();
        runtime.resolved = true;
    }

    void resolveBindings(ProcessorState &state, std::span<const Input::Types::DeviceInfo> devices, std::uint64_t revision)
    {
        const bool descriptorsChanged = !state.descriptorsResolved || revision != state.deviceRevision;

        for(std::size_t index = 0; index < state.bindings.size(); ++index)
        {
            if(descriptorsChanged || !state.bindings[index].resolved)
            {
                resolveBinding(state.profileState->bindings[index], state.bindings[index], *state.map, devices);
            }
        }

        if(descriptorsChanged || state.eventRoutesDirty)
        {
            std::unordered_map<Input::Types::ElementId, std::vector<EventControlRoute>, ElementRouteHash> routesByElement{};
            std::unordered_map<Input::Types::DeviceId, std::vector<EventControlRoute>, DeviceRouteHash> routesByDevice{};
            std::size_t controlCount = 0;
            for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
            {
                if(state.profileState->bindings[bindingIndex].enabled)
                {
                    controlCount += state.bindings[bindingIndex].controls.size();
                }
            }
            routesByElement.reserve(controlCount);
            routesByDevice.reserve(controlCount);
            for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
            {
                if(!state.profileState->bindings[bindingIndex].enabled)
                {
                    continue;
                }
                const BindingRuntime &binding = state.bindings[bindingIndex];
                for(std::size_t controlIndex = 0; controlIndex < binding.controls.size(); ++controlIndex)
                {
                    const ResolvedControl &control = binding.controls[controlIndex];
                    const EventControlRoute route{.bindingIndex = bindingIndex, .controlIndex = controlIndex};
                    routesByElement[control.ref.element].push_back(route);
                    routesByDevice[control.ref.device].push_back(route);
                }
            }
            state.routesByElement.swap(routesByElement);
            state.routesByDevice.swap(routesByDevice);
            state.eventRoutesDirty = false;
        }

        state.deviceRevision = revision;
        state.descriptorsResolved = true;
    }

    [[nodiscard]] BindingDeviceRuntime *deviceRuntime(BindingRuntime &binding, Input::Types::DeviceId device) noexcept
    {
        const auto found = std::find_if(
            binding.devices.begin(),
            binding.devices.end(),
            [device](const BindingDeviceRuntime &candidate)
            {
                return candidate.device == device;
            });
        return found == binding.devices.end() ? nullptr : &*found;
    }

    [[nodiscard]] const BindingDeviceRuntime *deviceRuntime(const BindingRuntime &binding, Input::Types::DeviceId device) noexcept
    {
        const auto found = std::find_if(
            binding.devices.begin(),
            binding.devices.end(),
            [device](const BindingDeviceRuntime &candidate)
            {
                return candidate.device == device;
            });
        return found == binding.devices.end() ? nullptr : &*found;
    }

    [[nodiscard]] ChordOrderDeviceRuntime *chordOrderDeviceRuntime(BindingRuntime &binding, Input::Types::DeviceId device) noexcept
    {
        const auto found = std::find_if(
            binding.chordOrderDevices.begin(),
            binding.chordOrderDevices.end(),
            [device](const ChordOrderDeviceRuntime &candidate)
            {
                return candidate.device == device;
            });
        return found == binding.chordOrderDevices.end() ? nullptr : &*found;
    }

    [[nodiscard]] const ChordOrderDeviceRuntime *chordOrderDeviceRuntime(const BindingRuntime &binding, Input::Types::DeviceId device) noexcept
    {
        const auto found = std::find_if(
            binding.chordOrderDevices.begin(),
            binding.chordOrderDevices.end(),
            [device](const ChordOrderDeviceRuntime &candidate)
            {
                return candidate.device == device;
            });
        return found == binding.chordOrderDevices.end() ? nullptr : &*found;
    }
} // namespace GameWIP::Action::Internal
