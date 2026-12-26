/// @file runtime_actions.h
/// @brief Runtime-owned Action map and evaluation.

#pragma once

#include "action/action.h"
#include "input/frame.h"
#include "input/types.h"
#include "status/result.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace GameWIP::Game::Runtime
{
    /// @brief Fixed application action definitions and runtime request state.
    class RuntimeActions final
    {
    public:
        RuntimeActions() = default;
        RuntimeActions(const RuntimeActions &) = delete;
        RuntimeActions &operator=(const RuntimeActions &) = delete;
        RuntimeActions(RuntimeActions &&) = delete;
        RuntimeActions &operator=(RuntimeActions &&) = delete;

        /// @brief Creates the runtime action map and initializes request state.
        [[nodiscard]] GameWIP::Status::Types::Result<void> initialize();

        /// @brief Borrows the fixed runtime Action map for Manager processor creation.
        [[nodiscard]] const GameWIP::Action::Map &map() const noexcept;

        /// @brief Consumes the request raised by the profile-report action.
        [[nodiscard]] bool takeBindingReportRequest() noexcept;

        /// @brief Consumes the F1 request to capture a replacement Boolean test binding.
        [[nodiscard]] bool takeBooleanRebindRequest() noexcept;

        /// @brief Consumes the F2 request to capture a replacement Scalar test binding.
        [[nodiscard]] bool takeScalarRebindRequest() noexcept;

        /// @brief Starts Boolean test binding capture from the current input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> startBooleanRebind(
            GameWIP::Action::Processor &processor,
            const GameWIP::Input::Types::Frame &baseline,
            GameWIP::Action::Types::UpdateScope scope);

        /// @brief Starts Scalar test binding capture from the current input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> startScalarRebind(
            GameWIP::Action::Processor &processor,
            const GameWIP::Input::Types::Frame &baseline,
            GameWIP::Action::Types::UpdateScope scope);

        /// @brief Advances an active binding capture using the current input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> updateBindingCapture(
            GameWIP::Action::Processor &processor,
            const GameWIP::Input::Types::Frame &frame,
            std::span<const GameWIP::Input::Types::DeviceInfo> devices,
            GameWIP::Action::Types::Seconds elapsed,
            GameWIP::Action::Types::UpdateScope scope);

        /// @brief Reports whether Boolean test binding capture is active.
        [[nodiscard]] bool bindingCaptureActive() const noexcept;

        /// @brief Consumes the F3 request to display the current Scalar test value.
        [[nodiscard]] bool takeScalarDisplayRequest() noexcept;

        /// @brief Returns the latest Scalar test action value when available.
        [[nodiscard]] std::optional<float> scalarTestValue(const GameWIP::Action::Processor &processor) const noexcept;

        /// @brief Returns whether the Boolean test action is currently active when available.
        [[nodiscard]] std::optional<bool> booleanTestValue(const GameWIP::Action::Processor &processor) const noexcept;

        /// @brief Returns the most recent Boolean test trigger kind, if it has triggered.
        [[nodiscard]] std::optional<GameWIP::Action::Types::Binding::TriggerKind> lastBooleanTrigger() const noexcept;

        /// @brief Formats the latest Scalar value, binding labels, and capture status for the live monitor.
        [[nodiscard]] std::string scalarMonitorMessage(const GameWIP::Action::Processor &processor) const;

        /// @brief Borrows the current profile entries for diagnostics.
        [[nodiscard]] std::span<const GameWIP::Action::Types::Binding::Info> bindings(const GameWIP::Action::Processor &processor) const noexcept;

        /// @brief Reports whether an action requested runtime exit.
        [[nodiscard]] bool exitRequested() const noexcept
        {
            return exitRequested_;
        }

    private:
        static void onExitTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onBindingReportTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onBooleanRebindTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onScalarRebindTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onScalarDisplayTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onBooleanTestTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;

        // Action definitions
        GameWIP::Action::Map map_{};
        std::optional<GameWIP::Action::BindingCapture> bindingCapture_{};
        GameWIP::Action::Types::ActionId scalarTestAction_{};
        GameWIP::Action::Types::ActionId booleanTestAction_{};
        std::optional<GameWIP::Action::Types::Binding::TriggerKind> lastBooleanTrigger_{};
        bool bindingCaptureIsScalar_ = false;
        std::string booleanBindingLabel_ = "unbound";
        std::string scalarBindingLabel_ = "unbound";
        std::uint64_t booleanTriggerCount_ = 0;

        // Runtime requests
        bool exitRequested_ = false;
        bool bindingReportRequested_ = false;
        bool booleanRebindRequested_ = false;
        bool scalarRebindRequested_ = false;
        bool scalarDisplayRequested_ = false;
    };
} // namespace GameWIP::Game::Runtime
