/// @file state.h
/// @brief Private state owned by the Win32 window-message backend.
#pragma once

#include <cstdint>

namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
{
    struct State
    {
        bool enabled = false;
        char16_t pendingHighSurrogate = 0;
    };
} // namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
