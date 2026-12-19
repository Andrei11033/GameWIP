/// @file control_events.h
/// @brief Internal entry points for opt-in Input control reporting.
#pragma once

#include "input/system.h"
#include "input/types.h"

#include <cstdint>

namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents
{
    /// ------------------------------------------------------------
    /// Debug control changes
    /// ------------------------------------------------------------

    /// @brief Logs enabled Input or sensor changes at Debug.
    void logChange(
        const GameWIP::Input::System &input,
        const GameWIP::Input::Types::Event &event,
        bool includeControlEvents,
        bool includeSensorEvents);

    /// ------------------------------------------------------------
    /// Trace events
    /// ------------------------------------------------------------

    /// @brief Logs enabled control or text events at Trace.
    void logTrace(
        const GameWIP::Input::System &input,
        const GameWIP::Input::Types::Event &event,
        std::uint64_t captureSequence,
        bool includeControlEvents,
        bool includeSensorEvents);
} // namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents
