/// @file backend_policy.h
/// @brief Default conflict priorities for the Microsoft GameInput backend.
#pragma once

#include "input/backends/backend.h"

namespace GameWIP::Input::Internal::Backends::GameInput::Win32
{
    inline constexpr Priorities kPriorities{
        .controlValue = 70,
        .deviceName = 80,
        .controlName = 90,
    };
} // namespace GameWIP::Input::Internal::Backends::GameInput::Win32
