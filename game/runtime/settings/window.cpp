/// @file window.cpp
/// @brief Builds the default runtime window description.

#include "runtime/settings/window.h"

namespace GameWIP::Game::Runtime::Settings
{
    GameWIP::Desktop::Types::Description windowDescription(std::optional<GameWIP::Desktop::Types::Display::MonitorId> targetMonitor)
    {
        GameWIP::Desktop::Types::Description description;
        description.title = kWindow.title;
        description.initialWindowMode = targetMonitor.has_value() ? GameWIP::Desktop::Types::WindowModes::borderlessFullscreen(*targetMonitor)
                                                                  : GameWIP::Desktop::Types::WindowModes::borderlessFullscreen();
        description.activation.visible = kWindow.visible;
        description.activation.requestFocus = kWindow.requestFocus;
        return description;
    }
} // namespace GameWIP::Game::Runtime::Settings
