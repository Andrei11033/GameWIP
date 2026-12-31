/// @file standard.cpp
/// @brief Shared names for the standard Input control vocabulary.

#include "input/standard.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace GameWIP::Input::Standard
{
    namespace
    {
        /// ------------------------------------------------------------
        /// Standard control labels
        /// ------------------------------------------------------------

        struct Name
        {
            Types::StandardId id;
            std::string_view text;
        };

        constexpr std::array kKeyboardNames{
            Name{Key::Enter, "Enter"},
            Name{Key::Escape, "Escape"},
            Name{Key::Backspace, "Backspace"},
            Name{Key::Tab, "Tab"},
            Name{Key::Space, "Space"},
            Name{Key::Minus, "-"},
            Name{Key::Equals, "="},
            Name{Key::LeftBracket, "["},
            Name{Key::RightBracket, "]"},
            Name{Key::Backslash, "\\"},
            Name{Key::Semicolon, ";"},
            Name{Key::Apostrophe, "'"},
            Name{Key::Grave, "`"},
            Name{Key::Comma, ","},
            Name{Key::Period, "."},
            Name{Key::Slash, "/"},
            Name{Key::CapsLock, "Caps Lock"},
            Name{Key::PrintScreen, "Print Screen"},
            Name{Key::ScrollLock, "Scroll Lock"},
            Name{Key::Pause, "Pause"},
            Name{Key::Insert, "Insert"},
            Name{Key::Home, "Home"},
            Name{Key::PageUp, "Page Up"},
            Name{Key::Delete, "Delete"},
            Name{Key::End, "End"},
            Name{Key::PageDown, "Page Down"},
            Name{Key::RightArrow, "Right Arrow"},
            Name{Key::LeftArrow, "Left Arrow"},
            Name{Key::DownArrow, "Down Arrow"},
            Name{Key::UpArrow, "Up Arrow"},
            Name{Key::NumLock, "Num Lock"},
            Name{Key::KeypadSlash, "Numpad /"},
            Name{Key::KeypadAsterisk, "Numpad *"},
            Name{Key::KeypadMinus, "Numpad -"},
            Name{Key::KeypadPlus, "Numpad +"},
            Name{Key::KeypadEnter, "Numpad Enter"},
            Name{Key::KeypadPeriod, "Numpad ."},
            Name{Key::Application, "Application"},
            Name{Key::LeftControl, "Left Control"},
            Name{Key::LeftShift, "Left Shift"},
            Name{Key::LeftAlt, "Left Alt"},
            Name{Key::LeftSuper, "Left Super"},
            Name{Key::RightControl, "Right Control"},
            Name{Key::RightShift, "Right Shift"},
            Name{Key::RightAlt, "Right Alt"},
            Name{Key::RightSuper, "Right Super"},
        };
        constexpr std::array<std::string_view, 26> kLetters{
            "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};
        constexpr std::array<std::string_view, 10> kDigits{"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
        constexpr std::array<std::string_view, 12> kFunctionKeys{"F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12"};
        constexpr std::array<std::string_view, 10>
            kKeypadDigits{"Numpad 1", "Numpad 2", "Numpad 3", "Numpad 4", "Numpad 5", "Numpad 6", "Numpad 7", "Numpad 8", "Numpad 9", "Numpad 0"};
        constexpr std::array<std::string_view, 18> kMouseNames{
            "Left",
            "Right",
            "Middle",
            "X1",
            "X2",
            "Movement",
            "Wheel",
            "Button6",
            "Button7",
            "Button8",
            "Button9",
            "Button10",
            "Button11",
            "Button12",
            "Button13",
            "Button14",
            "Button15",
            "Button16"};
        constexpr std::array<std::string_view, 25> kGamepadNames{
            "South",
            "East",
            "West",
            "North",
            "D-pad Up",
            "D-pad Down",
            "D-pad Left",
            "D-pad Right",
            "Left Shoulder",
            "Right Shoulder",
            "Back",
            "Start",
            "Guide",
            "Left Stick Button",
            "Right Stick Button",
            "Left Stick",
            "Right Stick",
            "Left Trigger",
            "Right Trigger",
            "Left Paddle",
            "Right Paddle",
            "Touchpad",
            "Miscellaneous",
            "Capture",
            "Mute",
        };
        constexpr std::array<std::string_view, 4> kSensorNames{"Acceleration", "Angular Velocity", "Magnetic Field", "Orientation"};

        template <std::size_t Size>
        [[nodiscard]] std::string_view indexedName(std::uint32_t code, std::uint32_t first, const std::array<std::string_view, Size> &names) noexcept
        {
            return code >= first && code - first < names.size() ? names[code - first] : std::string_view{};
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Control name lookup
    /// ------------------------------------------------------------

    std::string_view controlName(Types::StandardId id) noexcept
    {
        using Domain = Types::StandardDomain;
        if(id.domain == Domain::Keyboard)
        {
            if(auto name = indexedName(id.code, Key::A.code, kLetters); !name.empty())
            {
                return name;
            }
            if(auto name = indexedName(id.code, Key::Digit1.code, kDigits); !name.empty())
            {
                return name;
            }
            if(auto name = indexedName(id.code, Key::F1.code, kFunctionKeys); !name.empty())
            {
                return name;
            }
            if(auto name = indexedName(id.code, Key::Keypad1.code, kKeypadDigits); !name.empty())
            {
                return name;
            }
            for(const Name &entry : kKeyboardNames)
            {
                if(entry.id == id)
                {
                    return entry.text;
                }
            }
        }
        else if(id.domain == Domain::Mouse)
        {
            return indexedName(id.code, Mouse::Left.code, kMouseNames);
        }
        else if(id.domain == Domain::Gamepad)
        {
            return indexedName(id.code, Gamepad::South.code, kGamepadNames);
        }
        else if(id.domain == Domain::Pointer && id == Pointer::Position)
        {
            return "Position";
        }
        else if(id.domain == Domain::Sensor)
        {
            return indexedName(id.code, Sensor::Acceleration.code, kSensorNames);
        }
        return {};
    }
} // namespace GameWIP::Input::Standard
