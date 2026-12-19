/// @file state.h
/// @brief Private state owned by the Win32 DirectInput backend.
#pragma once

#include "input/types.h"

#include <array>
#include <cstdint>
#include <vector>

#include <windows.h>

namespace GameWIP::Input::Internal::Backends::DirectInput::Win32
{
    struct DeviceState
    {
        Types::DeviceId id{};
        GUID instance{};
        std::array<std::uint8_t, 256> keyboardState{};
    };

    struct State
    {
        HMODULE module = nullptr;
        void *nativeInterface = nullptr;
        bool ownsCom = false;
        bool enabled = false;
        std::vector<DeviceState> devices{};
    };
} // namespace GameWIP::Input::Internal::Backends::DirectInput::Win32
