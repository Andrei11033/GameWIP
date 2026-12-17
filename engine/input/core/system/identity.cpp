/// @file identity.cpp
/// @brief Resolves session-scoped device and element identities.

#include "input/internal/system_state.h"

#include <algorithm>

namespace GameWIP::Input
{
    /// ------------------------------------------------------------
    /// Descriptor identity lookup
    /// ------------------------------------------------------------

    std::size_t Internal::SystemState::findDeviceIndex(Types::DeviceId id) const noexcept
    {
        id = resolveDeviceId(id);

        for(std::size_t index = 0; index < devices.size(); ++index)
        {
            if(devices[index].id == id)
            {
                return index;
            }
        }

        return devices.size();
    }

    Types::DeviceId Internal::SystemState::resolveDeviceId(Types::DeviceId id) const noexcept
    {
        for(std::size_t pass = 0; pass < deviceAliases.size(); ++pass)
        {
            const auto alias = std::find_if(
                deviceAliases.begin(),
                deviceAliases.end(),
                [id](const auto &entry)
                {
                    return entry.first == id;
                });
            if(alias == deviceAliases.end() || alias->second == id)
            {
                break;
            }
            id = alias->second;
        }

        return id;
    }

    Types::ElementId Internal::SystemState::resolveElementId(Types::ElementId id) const noexcept
    {
        for(std::size_t pass = 0; pass < elementAliases.size(); ++pass)
        {
            const auto alias = std::find_if(
                elementAliases.begin(),
                elementAliases.end(),
                [id](const auto &entry)
                {
                    return entry.first == id;
                });
            if(alias == elementAliases.end() || alias->second == id)
            {
                break;
            }
            id = alias->second;
        }

        return id;
    }

    std::pair<std::size_t, std::size_t> Internal::SystemState::findElementIndex(Types::ElementId id) const noexcept
    {
        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);
        const std::size_t deviceIndex = findDeviceIndex(id.device);
        if(deviceIndex == devices.size())
        {
            return {devices.size(), 0};
        }
        const auto &elements = devices[deviceIndex].elements;

        for(std::size_t elementIndex = 0; elementIndex < elements.size(); ++elementIndex)
        {
            if(elements[elementIndex].id == id)
            {
                return {deviceIndex, elementIndex};
            }
        }

        return {devices.size(), elements.size()};
    }

    std::size_t Internal::SystemState::findStateIndex(Types::ElementId id) const noexcept
    {
        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);

        if(!id.isValid() || id.device.instance != instance || id.slot == 0)
        {
            return states.size();
        }

        const std::size_t index = static_cast<std::size_t>(id.slot - 1);
        return index < states.size() && states[index].id == id ? index : states.size();
    }

    Types::ElementInfo *Internal::SystemState::findElement(Types::ElementId id) noexcept
    {
        const auto [deviceIndex, elementIndex] = findElementIndex(id);
        return deviceIndex == devices.size() ? nullptr : &devices[deviceIndex].elements[elementIndex];
    }

    const Types::ElementInfo *Internal::SystemState::findElement(Types::ElementId id) const noexcept
    {
        const auto [deviceIndex, elementIndex] = findElementIndex(id);
        return deviceIndex == devices.size() ? nullptr : &devices[deviceIndex].elements[elementIndex];
    }

} // namespace GameWIP::Input
