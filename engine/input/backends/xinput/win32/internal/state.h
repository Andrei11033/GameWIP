/// @file state.h
/// @brief Private state owned by the Win32 XInput backend.
#pragma once

#include "input/platform/win32/internal/device_registry.h"

#include <array>
#include <cstddef>
#include <cstdint>

#include <windows.h>
#include <xinput.h>

namespace GameWIP::Input::Internal::Backends::XInput::Win32
{
    using ::GameWIP::Input::Internal::Win32::DeviceRegistry;

    struct ProviderState : DeviceRegistry
    {
        using DeviceRegistry::DeviceBinding;
        using DeviceRegistry::ElementBinding;
        using DeviceRegistry::ElementRole;

        static constexpr std::size_t kMaximumXInputDevices = 4;
        using XInputGetStateFunction = DWORD(WINAPI *)(DWORD, XINPUT_STATE *);

        bool xinputEnabled = false;
        HMODULE xinputModule = nullptr;
        XInputGetStateFunction xinputGetState = nullptr;
        bool xinputLoadAttempted = false;
        bool xinputFailureReported = false;
        std::array<DWORD, kMaximumXInputDevices> xinputPackets{};
        std::array<bool, kMaximumXInputDevices> xinputHasPackets{};
    };
} // namespace GameWIP::Input::Internal::Backends::XInput::Win32

namespace GameWIP::Input::Platform::Win32
{
    using XInputProviderState = ::GameWIP::Input::Internal::Backends::XInput::Win32::ProviderState;
}
