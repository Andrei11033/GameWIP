/// @file window.h
/// @brief Default runtime window presentation settings.

#pragma once

#include "desktop/window.h"

#include <optional>
#include <string_view>

namespace GameWIP::Game::Runtime::Settings
{
    /// @brief Fixed presentation defaults for the executable runtime window.
    struct WindowSettings
    {
        std::string_view logName;  ///< Short name used in lifecycle diagnostics.
        std::string_view title;    ///< Native title shown in the window frame.
        std::string_view modeName; ///< Stable mode label used in runtime-option logs.
        bool visible = true;       ///< Whether the initial window is visible.
        bool requestFocus = true;  ///< Whether opening requests keyboard focus.
    };

    inline constexpr WindowSettings kWindow{
        .logName = "Borderless fullscreen window",
        .title = "GameWIP Runtime",
        .modeName = "borderless_fullscreen",
        .visible = true,
        .requestFocus = true,
    };

    /// @brief Builds the initial window description for the selected display.
    [[nodiscard]] GameWIP::Desktop::Types::Description windowDescription(std::optional<GameWIP::Desktop::Types::Display::MonitorId> targetMonitor);
} // namespace GameWIP::Game::Runtime::Settings
