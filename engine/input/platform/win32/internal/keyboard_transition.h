/// @file keyboard_transition.h
/// @brief Shared transition record used to correlate Win32 keyboard providers.
#pragma once

#include "input/types.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace GameWIP::Input::Internal::Win32
{
    struct KeyboardTransition
    {
        std::uint32_t usage = 0;
        std::uint32_t messageTime = 0;
        Types::SurfaceId surface{};
        std::uint8_t captureDelay = 0;
        bool extended = false;
        bool pressed = false;
        bool valid = false;
        bool matched = false;
    };

    inline constexpr std::size_t kKeyboardTransitionCapacity = 64;

    struct KeyboardTransitionCoordinator
    {
        std::array<KeyboardTransition, kKeyboardTransitionCapacity> rawTransitions{};
        std::size_t nextRawTransition = 0;
        std::array<KeyboardTransition, kKeyboardTransitionCapacity> windowTransitions{};
        std::size_t windowTransitionHead = 0;
        std::size_t windowTransitionCount = 0;
    };
} // namespace GameWIP::Input::Internal::Win32
