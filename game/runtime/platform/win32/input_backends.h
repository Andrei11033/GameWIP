/// @file input_backends.h
/// @brief Internal Win32 input backend diagnostics.

#pragma once

#include "input/system.h"

namespace GameWIP::Game::Runtime::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Backend status reporting
    /// ------------------------------------------------------------

    /// @brief Logs selected and available Win32 input backend states at Trace.
    void logInputBackends(const GameWIP::Input::System &system);
} // namespace GameWIP::Game::Runtime::Platform::Win32
