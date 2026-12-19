/// @file runtime_actions.h
/// @brief Runtime-owned Action map and evaluation.

#pragma once

#include "action/action.h"
#include "input/frame.h"
#include "input/types.h"
#include "status/result.h"

#include <span>

namespace GameWIP::Game::Runtime
{
    /// @brief Fixed application actions evaluated from each captured Input frame.
    class RuntimeActions final
    {
    public:
        RuntimeActions() = default;
        RuntimeActions(const RuntimeActions &) = delete;
        RuntimeActions &operator=(const RuntimeActions &) = delete;
        RuntimeActions(RuntimeActions &&) = delete;
        RuntimeActions &operator=(RuntimeActions &&) = delete;

        /// @brief Creates the runtime action map and its default profile.
        [[nodiscard]] GameWIP::Status::Types::Result<void> initialize();

        /// @brief Evaluates one captured Input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> update(
            const GameWIP::Input::Types::Frame &frame,
            std::span<const GameWIP::Input::Types::DeviceInfo> devices,
            GameWIP::Action::Types::Seconds elapsed);

        /// @brief Consumes the request raised by the profile-report action.
        [[nodiscard]] bool takeBindingReportRequest() noexcept;

        /// @brief Borrows the current profile entries for diagnostics.
        [[nodiscard]] std::span<const GameWIP::Action::Types::Binding::Info> bindings() const noexcept;

        /// @brief Reports whether an action requested runtime exit.
        [[nodiscard]] bool exitRequested() const noexcept
        {
            return exitRequested_;
        }

    private:
        static void onExitTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onBindingReportTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;

        // Action processing
        GameWIP::Action::Processor processor_{};

        // Runtime requests
        bool exitRequested_ = false;
        bool bindingReportRequested_ = false;
    };
} // namespace GameWIP::Game::Runtime
