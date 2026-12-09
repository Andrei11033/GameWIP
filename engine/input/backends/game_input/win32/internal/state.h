/// @file state.h
/// @brief Private state owned by the Win32 GameInput backend.
#pragma once

#include "input/platform/win32/internal/device_registry.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <windows.h>

namespace GameWIP::Input::Internal::Backends::GameInput::Win32
{
    using ::GameWIP::Input::Internal::Win32::DeviceRegistry;

    struct GameInputDeviceEvent
    {
        void *device = nullptr;
        std::uint32_t currentStatus = 0;
        std::uint32_t previousStatus = 0;
    };

    struct GameInputDeviceState
    {
        Types::DeviceId id{};
        std::uint32_t nativeKind = 0;
        std::array<std::uint64_t, 4> keyboardUsageBits{};
        std::array<std::int64_t, 4> mouseTotals{};
        std::uint16_t keyboardElementCount = 0;
        bool hasGamepad = false;
        bool mouseHasTotals = false;
    };

    struct ProviderState : DeviceRegistry
    {
        using DeviceRegistry::DeviceBinding;
        using DeviceRegistry::ElementBinding;
        using DeviceRegistry::ElementRole;
        using GameInputDeviceState = ::GameWIP::Input::Internal::Backends::GameInput::Win32::GameInputDeviceState;
        using GameInputDeviceEvent = ::GameWIP::Input::Internal::Backends::GameInput::Win32::GameInputDeviceEvent;

        static constexpr std::size_t kMaximumGameInputDevices = 64;
        static constexpr std::size_t kGameInputEventCapacity = kMaximumGameInputDevices * 2;

        bool gameInputEnabled = false;
        std::vector<GameInputDeviceState> gameInputDevices{};
        std::array<GameInputDeviceEvent, kGameInputEventCapacity> gameInputEvents{};
        SRWLOCK gameInputEventLock{};
        std::size_t gameInputEventHead = 0;
        std::size_t gameInputEventCount = 0;
        std::uint64_t gameInputDroppedNotifications = 0;
        bool gameInputEnumerationPending = false;
        HMODULE gameInputModule = nullptr;
        void *gameInput = nullptr;
        std::uint64_t gameInputCallbackToken = 0;
        std::uint64_t gameInputRetiredCallbackToken = 0;
        std::uint64_t nextAnonymousGameInputSource = 1;
    };
} // namespace GameWIP::Input::Internal::Backends::GameInput::Win32

namespace GameWIP::Input::Platform::Win32
{
    using GameInputDeviceState = ::GameWIP::Input::Internal::Backends::GameInput::Win32::GameInputDeviceState;
    using GameInputProviderState = ::GameWIP::Input::Internal::Backends::GameInput::Win32::ProviderState;
} // namespace GameWIP::Input::Platform::Win32
