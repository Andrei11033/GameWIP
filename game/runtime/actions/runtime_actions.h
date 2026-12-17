/// @file runtime_actions.h
/// @brief Runtime-owned action definitions and evaluation.

#pragma once

#include "action/action.h"
#include "input/frame.h"
#include "input/types.h"
#include "status/result.h"

#include <span>

namespace GameWIP::Game::Runtime
{
    /// @brief Runtime action map and its frame processor.
    class RuntimeActions final
    {
    public:
        RuntimeActions() = default;
        RuntimeActions(const RuntimeActions &) = delete;
        RuntimeActions &operator=(const RuntimeActions &) = delete;
        RuntimeActions(RuntimeActions &&) = delete;
        RuntimeActions &operator=(RuntimeActions &&) = delete;

        /// @brief Creates the base action map, profile, and processor.
        [[nodiscard]] GameWIP::Status::Types::Result<void> initialize();

        /// @brief Evaluates one captured Input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> update(
            const GameWIP::Input::Types::Frame &frame,
            std::span<const GameWIP::Input::Types::DeviceInfo> devices,
            GameWIP::Action::Types::Seconds elapsed);

        /// @brief Reports whether an action requested runtime exit.
        [[nodiscard]] bool exitRequested() const noexcept
        {
            return exitRequested_;
        }

    private:
        static void onExitActivated(void *userData, const GameWIP::Action::Types::StateEvent &) noexcept;

        // Runtime requests
        bool exitRequested_ = false;

        // Action evaluation
        GameWIP::Action::Processor processor_{};
    };
} // namespace GameWIP::Game::Runtime
