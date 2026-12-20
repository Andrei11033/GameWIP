/// @file state.h
/// @brief Private state owned by the Win32 Raw Input backend.
#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include <windows.h>

namespace GameWIP::Input::Internal::Backends::RawInput::Win32
{
    struct State
    {
        bool enabled = false;
        std::vector<std::pair<USHORT, USHORT>> registeredCollections{};
    };
} // namespace GameWIP::Input::Internal::Backends::RawInput::Win32
