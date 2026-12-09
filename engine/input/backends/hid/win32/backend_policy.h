/// @file backend_policy.h
/// @brief Default conflict priorities for the Win32 HID backend.
#pragma once

#include "input/backends/backend.h"

namespace GameWIP::Input::Internal::Backends::Hid::Win32
{
    inline constexpr Priorities kPriorities{
        .controlValue = 90,
        .deviceName = 100,
        .controlName = 100,
    };
} // namespace GameWIP::Input::Internal::Backends::Hid::Win32
