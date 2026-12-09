/// @file backend_policy.h
/// @brief Default conflict priorities for DirectInput.
#pragma once

#include "input/backends/backend.h"

namespace GameWIP::Input::Internal::Backends::DirectInput::Win32
{
    inline constexpr Priorities kPriorities{
        .controlValue = 60,
        .deviceName = 70,
        .controlName = 70,
    };
} // namespace GameWIP::Input::Internal::Backends::DirectInput::Win32
