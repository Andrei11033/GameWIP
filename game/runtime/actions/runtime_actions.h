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

        /// @brief Consumes the F1 request to capture a replacement Boolean test binding.
        [[nodiscard]] bool takeBooleanRebindRequest() noexcept;

        /// @brief Consumes the F2 request to capture a replacement Scalar test binding.
        [[nodiscard]] bool takeScalarRebindRequest() noexcept;

        /// @brief Starts Boolean test binding capture from the current input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> startBooleanRebind(const GameWIP::Input::Types::Frame &baseline);

        /// @brief Starts Scalar test binding capture from the current input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> startScalarRebind(const GameWIP::Input::Types::Frame &baseline);

        /// @brief Advances an active binding capture using the current input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<void> updateBindingCapture(
            const GameWIP::Input::Types::Frame &frame,
            std::span<const GameWIP::Input::Types::DeviceInfo> devices,
            GameWIP::Action::Types::Seconds elapsed);

        /// @brief Reports whether Boolean test binding capture is active.
        [[nodiscard]] bool bindingCaptureActive() const noexcept;

        /// @brief Consumes the F3 request to display the current Scalar test value.
        [[nodiscard]] bool takeScalarDisplayRequest() noexcept;

        /// @brief Returns the latest Scalar test action value when available.
        [[nodiscard]] std::optional<float> scalarTestValue() const noexcept;

        /// @brief Returns whether the Boolean test action is currently active when available.
        [[nodiscard]] std::optional<bool> booleanTestValue() const noexcept;

        /// @brief Returns the most recent Boolean test trigger kind, if it has triggered.
        [[nodiscard]] std::optional<GameWIP::Action::Types::Binding::TriggerKind> lastBooleanTrigger() const noexcept;

        /// @brief Formats the latest Scalar value, binding labels, and capture status for the live monitor.
        [[nodiscard]] std::string scalarMonitorMessage() const;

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
        static void onBooleanRebindTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onScalarRebindTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onScalarDisplayTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;
        static void onBooleanTestTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &event) noexcept;

        // Action processing
        GameWIP::Action::Processor processor_{};
        std::optional<GameWIP::Action::BindingSession> bindingSession_{};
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
