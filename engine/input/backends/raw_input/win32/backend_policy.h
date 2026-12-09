/// @file backend_policy.h
/// @brief Default conflict priorities for the Win32 Raw Input backend.
#pragma once

#include "input/backends/backend.h"

namespace GameWIP::Input::Internal::Backends::RawInput::Win32
{
    inline constexpr Priorities kPriorities{
        .controlValue = 100,
        .deviceName = 90,
        .controlName = 80,
    };
} // namespace GameWIP::Input::Internal::Backends::RawInput::Win32
