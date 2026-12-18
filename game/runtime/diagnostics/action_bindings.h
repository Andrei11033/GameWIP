/// @file action_bindings.h
/// @brief Runtime diagnostics for editable Action profile bindings.

#pragma once

#include "action/types.h"

#include <cstddef>
#include <span>
#include <string_view>

namespace GameWIP::Game::RuntimeDiagnostics
{
    /// ------------------------------------------------------------
    /// Action binding reports
    /// ------------------------------------------------------------

    /// @brief Logs the current profile definitions at Debug, one binding per record.
    void logActionBindings(std::span<const GameWIP::Action::Types::Binding::Info> bindings);

    /// @brief Logs a captured input control without implying a profile edit.
    void logCapturedActionControl(const GameWIP::Action::Types::Binding::Captured &captured);

    /// @brief Logs one binding applied by interactive capture at Info.
    void logAppliedActionBinding(const GameWIP::Action::Types::Binding::Info &binding, std::string_view editMode, std::size_t removedBindingCount);
} // namespace GameWIP::Game::RuntimeDiagnostics
