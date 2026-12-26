/// @file action_reports.h
/// @brief Runtime reporting for Action requests.

#pragma once

#include "runtime/actions/runtime_actions.h"
#include "window_manager/window_manager.h"

namespace GameWIP::Game::Runtime::Internal
{
    /// @brief Logs the current Action profile when its report action fires.
    void reportActionRequests(
        GameWIP::WindowManager::Manager &manager,
        GameWIP::Desktop::Types::WindowId window,
        RuntimeActions &actions);

    /// @brief Closes Runtime Action reporting dialogs while their managed owner Window is still alive.
    void closeActionReports(GameWIP::WindowManager::Manager &manager, GameWIP::Desktop::Types::WindowId window);
} // namespace GameWIP::Game::Runtime::Internal
