/// @file runtime_input.h
/// @brief Win32 Input backend configuration and reporting helpers.

#pragma once

#include "input/system.h"
#include "runtime/options/runtime_options.h"

namespace GameWIP::Game::Runtime
{
    namespace Input = GameWIP::Input;

    /// ------------------------------------------------------------
    /// Runtime Input configuration helpers
    /// ------------------------------------------------------------

    struct RuntimeInput final
    {
        /// @brief Applies explicit backend command-line selection to Input configuration.
        static void applyBackendSelection(const Options &options, Input::Types::Configuration &configuration);

        /// @brief Logs backend state while called inside Manager::withInput().
        static void logBackends(const Input::System &system);
    };
} // namespace GameWIP::Game::Runtime
