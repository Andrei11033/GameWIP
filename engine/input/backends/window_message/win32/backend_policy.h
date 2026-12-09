/// @file backend_policy.h
/// @brief Default conflict priorities for the Win32 window-message backend.
#pragma once

#include "input/backends/backend.h"

namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
{
    inline constexpr Priorities kPriorities{
        .controlValue = 50,
        .deviceName = 50,
        .controlName = 50,
    };
} // namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
