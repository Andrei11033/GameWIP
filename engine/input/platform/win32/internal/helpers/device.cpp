/// @file device.cpp
/// @brief Shared Win32 device registration helpers.

#include "input/platform/win32/internal/device_helpers.h"
#include "input/internal/decoder_state.h"
#include "input/internal/value.h"

#include <algorithm>
#include <string>

namespace GameWIP::Input::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Logical device registration
    /// ------------------------------------------------------------

    void appendDeviceEvent(
        SystemState &state,
        Types::EventKind kind,
        Types::EventCause cause,
        Types::DeviceId device,
        std::uint64_t revision) noexcept
    {
        state.appendEvent({
            .timestamp = now(),
            .kind = kind,
            .cause = cause,
            .data = Types::DeviceEvent{device, revision},
        });
    }

    [[nodiscard]] Types::DeviceInfo *findLogicalDevice(SystemState &state, std::string_view persistentKey) noexcept
    {
        if(persistentKey.empty())
        {
            return nullptr;
        }

        for(Types::DeviceInfo &device : state.devices)
        {
            if(static_cast<unsigned int>(device.identityConfidence) >= static_cast<unsigned int>(Types::IdentityConfidence::ConnectionPath) &&
               device.persistentKey == persistentKey)
            {
                return &device;
            }
        }

        const auto alias = std::find_if(
            state.deviceIdentityAliases.begin(),
            state.deviceIdentityAliases.end(),
            [persistentKey](const SystemState::DeviceIdentityAlias &entry)
            {
                return entry.key == persistentKey;
            });
        if(alias != state.deviceIdentityAliases.end())
        {
            const std::size_t deviceIndex = state.findDeviceIndex(alias->device);
            if(deviceIndex != state.devices.size())
            {
                return &state.devices[deviceIndex];
            }
        }

        return nullptr;
    }

    void publishDeviceRegistration(
        SystemState &state,
        const Types::DeviceInfo &descriptor,
        bool newLogicalDevice,
        bool logicalWasConnected,
        bool connected) noexcept
    {
        if(newLogicalDevice)
        {
            if(!connected)
            {
                return;
            }

            ++state.health.activeDeviceCount;
            appendDeviceEvent(state, Types::EventKind::DeviceConnected, Types::EventCause::Reported, descriptor.id, descriptor.descriptorRevision);
            Internal::processDecodersImmediately(state);
            return;
        }

        if(!logicalWasConnected && connected)
        {
            ++state.health.activeDeviceCount;
            appendDeviceEvent(
                state,
                Types::EventKind::DeviceConnected,
                Types::EventCause::Resynchronized,
                descriptor.id,
                descriptor.descriptorRevision);
            Internal::processDecodersImmediately(state);
            return;
        }

        appendDeviceEvent(state, Types::EventKind::DeviceChanged, Types::EventCause::SourceChanged, descriptor.id, descriptor.descriptorRevision);
        Internal::processDecodersImmediately(state);
    }

    /// ------------------------------------------------------------
    /// Element descriptors
    /// ------------------------------------------------------------

    [[nodiscard]] std::string standardKey(Types::StandardId standard)
    {
        return "standard:" + std::to_string(static_cast<unsigned int>(standard.domain)) + ":" + std::to_string(standard.code);
    }

    [[nodiscard]] Types::NumericInfo numericInfo(
        Types::NumericStorage storage,
        std::optional<Types::Scalar> minimum,
        std::optional<Types::Scalar> maximum,
        Types::Unit unit) noexcept
    {
        Types::NumericInfo numeric{
            .nativeStorage = storage,
            .minimum = minimum,
            .maximum = maximum,
            .unit = unit,
        };
        Internal::declareRangeNormalization(numeric);
        return numeric;
    }

    [[nodiscard]] Types::ComponentInfo component(std::uint8_t index, std::string_view name, Types::NumericInfo numeric)
    {
        return Types::ComponentInfo{
            .index = index,
            .name = std::string(name),
            .numeric = numeric,
        };
    }
} // namespace GameWIP::Input::Platform::Win32
