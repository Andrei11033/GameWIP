/// @file action_reports.h
/// @brief Runtime reporting for Action capture and profile changes.

#pragma once

#include "runtime/actions/runtime_actions.h"

#include <optional>

namespace GameWIP::Game::Runtime::Internal
{
    namespace Action = GameWIP::Action;

    /// @brief Side effects requested by newly reported Action profile changes.
    struct ActionReportEffects
    {
        // Test-action profile changes
        std::optional<Action::Types::Binding::Id> numericTestBinding{};
        bool testBindingsReplaced = false;
    };

    /// @brief Logs pending Action events and returns effects for the runtime loop.
    [[nodiscard]] ActionReportEffects reportActionRequests(RuntimeActions &actions);
} // namespace GameWIP::Game::Runtime::Internal
