/// @file action_map.h
/// @brief Runtime-owned Action map configuration.

#pragma once

#include "action/action.h"

namespace GameWIP::Game::Runtime::Settings
{
    /// @brief Callbacks supplied by the runtime's fixed Action map.
    struct ActionMapCallbacks
    {
        GameWIP::Action::Types::ActionCallbacks exit{};          ///< Application exit action.
        GameWIP::Action::Types::ActionCallbacks report{};        ///< Binding report action.
        GameWIP::Action::Types::ActionCallbacks rebindBoolean{}; ///< Boolean test binding capture action.
        GameWIP::Action::Types::ActionCallbacks rebindScalar{};  ///< Scalar test binding capture action.
        GameWIP::Action::Types::ActionCallbacks showScalar{};    ///< Scalar test value display action.
        GameWIP::Action::Types::ActionCallbacks booleanTest{};   ///< Boolean test action.
    };

    /// @brief Builds the runtime action and default binding definitions.
    [[nodiscard]] GameWIP::Action::MapDefinition actionMap(const ActionMapCallbacks &callbacks);
} // namespace GameWIP::Game::Runtime::Settings
