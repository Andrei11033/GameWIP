/// @file numeric_binding_monitor.h
/// @brief Private runtime window for observing a captured numeric action binding.

#pragma once

#include "runtime/actions/runtime_actions.h"

#include "desktop/dialogs.h"

#include <chrono>
#include <optional>
#include <string>

namespace GameWIP::Game::Runtime::Internal
{
    namespace Action = GameWIP::Action;

    /// @brief Displays the current status and action value for one numeric binding.
    class NumericBindingMonitor final
    {
    public:
        /// @brief Opens or switches the monitor to the supplied numeric binding.
        void open(GameWIP::Desktop::Window &window, const RuntimeActions &actions, const Action::Types::Binding::Info &binding);

        /// @brief Refreshes the displayed status and value, or closes a cancelled monitor.
        void update(const RuntimeActions &actions);

        /// @brief Closes the dialog and clears the monitored binding.
        void close();

    private:
        // Dialog and selected binding
        GameWIP::Desktop::ProgressDialog dialog_{};
        std::optional<Action::Types::Binding::Id> binding_{};
        std::string actionKey_{};
        std::string controlName_{};

        // Throttled refresh cadence
        std::chrono::steady_clock::time_point nextUpdate_{};
    };
} // namespace GameWIP::Game::Runtime::Internal
