/// @file device_state.cpp
/// @brief Shared Win32 Input device state updates.

#include "input/platform/win32/internal/device_helpers.h"
#include "input/internal/decoder_state.h"

#include <algorithm>

namespace GameWIP::Input::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Device value and connection state
    /// ------------------------------------------------------------

    [[nodiscard]] static Types::SourceInfo *sourceInfo(SystemState &state, const DeviceBinding &device) noexcept
    {
        const std::size_t deviceIndex = state.findDeviceIndex(device.id);
        if(deviceIndex == state.devices.size())
        {
            return nullptr;
        }

        Types::DeviceInfo &descriptor = state.devices[deviceIndex];
        const auto source = std::find_if(
            descriptor.sources.begin(),
            descriptor.sources.end(),
            [&device](const Types::SourceInfo &candidate)
            {
                return candidate.backend == device.sourceBackend && candidate.persistentKey == device.sourcePersistentKey;
            });
        return source == descriptor.sources.end() ? nullptr : &*source;
    }

    [[nodiscard]] static bool hasActiveSource(const Types::DeviceInfo &device) noexcept
    {
        return std::any_of(
            device.sources.begin(),
            device.sources.end(),
            [](const Types::SourceInfo &source)
            {
                return source.active;
            });
    }

    [[nodiscard]] static bool hasActiveSourceBinding(const SystemState &state, const DeviceRegistry &registry, const DeviceBinding &device) noexcept
    {
        if(device.sourcePersistentKey.empty())
        {
            return std::any_of(
                registry.devices.begin(),
                registry.devices.end(),
                [&device](const DeviceBinding &candidate)
                {
                    return &candidate == &device && candidate.connected;
                });
        }

        return std::any_of(
            registry.devices.begin(),
            registry.devices.end(),
            [&state, &device](const DeviceBinding &candidate)
            {
                return candidate.connected && candidate.sourceBackend == device.sourceBackend &&
                       candidate.sourcePersistentKey == device.sourcePersistentKey &&
                       state.resolveDeviceId(candidate.id) == state.resolveDeviceId(device.id);
            });
    }

    [[nodiscard]] static bool hasActiveElementSource(
        const SystemState &state,
        const DeviceRegistry &registry,
        Types::DeviceId device,
        Types::ElementId element) noexcept
    {
        return std::any_of(
            registry.devices.begin(),
            registry.devices.end(),
            [&state, device, element](const DeviceBinding &candidate)
            {
                if(!candidate.connected || state.resolveDeviceId(candidate.id) != state.resolveDeviceId(device))
                {
                    return false;
                }

                return std::any_of(
                    candidate.elements.begin(),
                    candidate.elements.end(),
                    [&state, element](const ElementBinding &binding)
                    {
                        return state.resolveElementId(binding.id) == state.resolveElementId(element);
                    });
            });
    }

    void invalidateDevice(SystemState &state, DeviceRegistry &registry, DeviceBinding &device, Types::EventCause cause) noexcept
    {
        if(!device.connected)
        {
            return;
        }

        const std::size_t deviceIndex = state.findDeviceIndex(device.id);
        if(deviceIndex == state.devices.size())
        {
            device.connected = false;
            return;
        }

        Types::DeviceInfo &descriptor = state.devices[deviceIndex];
        const bool logicalWasConnected = descriptor.connected;
        device.connected = false;
        bool sourceChanged = false;
        if(Types::SourceInfo *source = sourceInfo(state, device); source != nullptr)
        {
            const bool sourceWasActive = source->active;
            source->active = hasActiveSourceBinding(state, registry, device);
            sourceChanged = sourceWasActive != source->active;
        }

        descriptor.connected = hasActiveSource(descriptor);
        const bool logicalConnectionChanged = logicalWasConnected != descriptor.connected;
        const bool descriptorChanged = sourceChanged || logicalConnectionChanged;
        bool invalidatedElements = false;
        if(descriptorChanged)
        {
            descriptor.descriptorRevision = ++state.deviceRevision;
        }

        for(const Types::ElementInfo &element : descriptor.elements)
        {
            if(hasActiveElementSource(state, registry, descriptor.id, element.id))
            {
                continue;
            }
            Types::ElementState *elementState = findState(state, element.id);
            if(elementState == nullptr)
            {
                continue;
            }
            if(elementState->validity == Types::ValueValidity::Unavailable)
            {
                continue;
            }

            const bool previousKnown = elementState->validity == Types::ValueValidity::Valid;
            elementState->validity = Types::ValueValidity::Unavailable;
            invalidatedElements = true;
            state.appendEvent({
                .timestamp = now(),
                .kind = Types::EventKind::ElementInvalidated,
                .cause = cause,
                .data =
                    Types::ElementEvent{
                        .id = element.id,
                        .value = elementState->value,
                        .previousValue = elementState->value,
                        .previousKnown = previousKnown,
                    },
            });
        }

        if(logicalConnectionChanged && descriptor.connected)
        {
            appendDeviceEvent(state, Types::EventKind::DeviceChanged, cause, descriptor.id, descriptor.descriptorRevision);
            Internal::processDecodersImmediately(state);
            return;
        }

        if(logicalConnectionChanged && !descriptor.connected)
        {
            if(state.health.activeDeviceCount != 0)
            {
                --state.health.activeDeviceCount;
            }

            appendDeviceEvent(state, Types::EventKind::DeviceDisconnected, cause, descriptor.id, state.deviceRevision);
        }
        else if(descriptorChanged)
        {
            appendDeviceEvent(state, Types::EventKind::DeviceChanged, cause, descriptor.id, descriptor.descriptorRevision);
        }

        if(descriptorChanged || invalidatedElements)
        {
            Internal::processDecodersImmediately(state);
        }
    }

    void reconnectDevice(SystemState &state, DeviceRegistry &registry, DeviceBinding &device) noexcept
    {
        if(device.connected)
        {
            return;
        }

        const std::size_t deviceIndex = state.findDeviceIndex(device.id);
        if(deviceIndex == state.devices.size())
        {
            return;
        }
        Types::DeviceInfo &descriptor = state.devices[deviceIndex];
        const bool logicalWasConnected = descriptor.connected;
        Types::SourceInfo *source = sourceInfo(state, device);
        const bool sourceWasActive = source != nullptr && source->active;
        device.connected = true;
        if(source != nullptr)
        {
            source->active = hasActiveSourceBinding(state, registry, device);
        }

        descriptor.connected = hasActiveSource(descriptor);
        const bool sourceChanged = source != nullptr && sourceWasActive != source->active;
        const bool logicalConnectionChanged = logicalWasConnected != descriptor.connected;
        if(sourceChanged || logicalConnectionChanged)
        {
            descriptor.descriptorRevision = ++state.deviceRevision;
        }

        for(const ElementBinding &binding : device.elements)
        {
            Types::ElementState *elementState = findState(state, binding.id);
            if(elementState != nullptr && elementState->validity == Types::ValueValidity::Unavailable)
            {
                elementState->validity = Types::ValueValidity::Unknown;
            }
        }

        if(logicalConnectionChanged && descriptor.connected)
        {
            ++state.health.activeDeviceCount;
            appendDeviceEvent(
                state,
                Types::EventKind::DeviceConnected,
                Types::EventCause::Resynchronized,
                descriptor.id,
                descriptor.descriptorRevision);
            Internal::processDecodersImmediately(state);
        }
        else if(sourceChanged || logicalConnectionChanged)
        {
            appendDeviceEvent(state, Types::EventKind::DeviceChanged, Types::EventCause::SourceChanged, descriptor.id, descriptor.descriptorRevision);
            Internal::processDecodersImmediately(state);
        }
    }
} // namespace GameWIP::Input::Platform::Win32
