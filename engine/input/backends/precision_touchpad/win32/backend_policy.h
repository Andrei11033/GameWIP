/// @file backend_policy.h
/// @brief Default conflict priorities for the Win32 Precision Touchpad backend.
#pragma once

#include "input/backends/backend.h"

namespace GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32
{
    inline constexpr Priorities kPriorities{
        .controlValue = 90,
        .deviceName = 60,
        .controlName = 80,
    };
} // namespace GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32
