/// @file decoder_controls.h
/// @brief Defines stable DualSense touch control keys and labels.
#pragma once

#include <array>
#include <string_view>

namespace GameWIP::Input::Extensions::DualSense::Internal::Controls
{
    /// ------------------------------------------------------------
    /// Touch contact controls
    /// ------------------------------------------------------------

    /// @brief Stable decoder keys and display labels for one touch contact.
    struct TouchContactDefinition
    {
        std::string_view activeKey{};
        std::string_view activeName{};
        std::string_view identifierKey{};
        std::string_view identifierName{};
        std::string_view positionKey{};
        std::string_view positionName{};
    };

    inline constexpr std::array<TouchContactDefinition, 2> kTouchContacts{{
        {
            .activeKey = "touchpad.contact.0.active",
            .activeName = "Touch contact 1 active",
            .identifierKey = "touchpad.contact.0.identifier",
            .identifierName = "Touch contact 1 identifier",
            .positionKey = "touchpad.contact.0.position",
            .positionName = "Touch contact 1 position",
        },
        {
            .activeKey = "touchpad.contact.1.active",
            .activeName = "Touch contact 2 active",
            .identifierKey = "touchpad.contact.1.identifier",
            .identifierName = "Touch contact 2 identifier",
            .positionKey = "touchpad.contact.1.position",
            .positionName = "Touch contact 2 position",
        },
    }};
} // namespace GameWIP::Input::Extensions::DualSense::Internal::Controls
