/// @file action_reports.h
/// @brief Runtime reporting for Action requests.

#pragma once

#include "runtime/actions/runtime_actions.h"

#include "desktop/window.h"

namespace GameWIP::Game::Runtime::Internal
{
    /// @brief Logs the current Action profile when its report action fires.
    void reportActionRequests(
        RuntimeActions &actions,
        GameWIP::Desktop::Window &window,
        const GameWIP::Input::Types::Frame &frame,
        std::span<const GameWIP::Input::Types::DeviceInfo> devices,
        GameWIP::Action::Types::Seconds elapsed);
} // namespace GameWIP::Game::Runtime::Internal
