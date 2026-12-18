/// @file action_reports.h
/// @brief Runtime reporting for Action requests.

#pragma once

#include "runtime/actions/runtime_actions.h"

namespace GameWIP::Game::Runtime::Internal
{
    /// @brief Logs the current Action profile when its report action fires.
    void reportActionRequests(RuntimeActions &actions);
} // namespace GameWIP::Game::Runtime::Internal
