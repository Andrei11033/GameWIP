/// @file binding_capture_prompt.h
/// @brief Runtime configuration flow for interactive Action binding capture.

#pragma once

#include "runtime/actions/runtime_actions.h"
#include "runtime/window/window_loop.h"

namespace GameWIP::Game::Runtime::Internal
{
    /// @brief Shows the binding setup prompts and starts capture after consuming their Input events.
    void handleBindingCaptureRequest(
        GameWIP::Desktop::Window &window,
        GameWIP::Input::System &input,
        GameWIP::Input::Types::Frame &frame,
        RuntimeActions &actions,
        EventLoopSummary &summary,
        std::chrono::steady_clock::time_point &previousActionUpdateAt);
} // namespace GameWIP::Game::Runtime::Internal
