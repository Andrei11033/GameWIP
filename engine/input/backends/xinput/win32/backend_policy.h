/// @file backend_policy.h
/// @brief Default conflict priorities for XInput.
#pragma once

#include "input/backends/backend.h"

namespace GameWIP::Input::Internal::Backends::XInput::Win32
{
    inline constexpr Priorities kPriorities{
        .controlValue = 80,
        .deviceName = 40,
        .controlName = 60,
    };
} // namespace GameWIP::Input::Internal::Backends::XInput::Win32
