/// @file action_bindings.h
/// @brief Runtime diagnostics for editable Action profile bindings.

#pragma once

#include "action/types.h"

#include <span>

namespace GameWIP::Game::RuntimeDiagnostics
{
    /// ------------------------------------------------------------
    /// Action binding reports
    /// ------------------------------------------------------------

    /// @brief Logs the current profile definitions at Debug, one binding per record.
    void logActionBindings(std::span<const GameWIP::Action::Types::Binding::Info> bindings);

} // namespace GameWIP::Game::RuntimeDiagnostics
