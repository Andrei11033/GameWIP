/// @file state.h
/// @brief Private state owned by the Win32 Raw Input backend.
#pragma once

#include <array>
#include <cstddef>
#include <utility>

#include <windows.h>

namespace GameWIP::Input::Internal::Backends::RawInput::Win32
{
    struct State
    {
        static constexpr std::size_t kMaximumRegisteredCollections = 128;

        bool enabled = false;
        std::array<std::pair<USHORT, USHORT>, kMaximumRegisteredCollections> registeredCollections{};
        std::size_t registeredCollectionCount = 0;
    };
} // namespace GameWIP::Input::Internal::Backends::RawInput::Win32
