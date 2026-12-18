/// @file runtime_actions.h
/// @brief Runtime-owned action definitions and evaluation.

#pragma once

#include "action/action.h"
#include "input/frame.h"
#include "input/types.h"
#include "status/result.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace GameWIP::Game::Runtime
{
    /// @brief Runtime action whose binding is being edited.
    enum class RebindTarget : std::uint8_t
    {
        ButtonTest,
        ScalarTest,
        Vector2Test
    };

    /// @brief Whether a captured binding replaces or extends the profile.
    enum class BindingEditMode : std::uint8_t
    {
        Replace,
        Add
    };

    /// @brief Input source selected before an interactive binding capture.
    enum class BindingSourceMode : std::uint8_t
    {
        Automatic,
        Chord,
        AxisThreshold,
        ContinuousValue
    };

    /// @brief Input continuity transition during an active binding capture.
    enum class CaptureRecoveryNotice : std::uint8_t
    {
        Paused,
        Resumed
    };

    /// @brief Test-action values changed during one runtime update.
    struct TestValueChanges
    {
        bool button = false;  ///< The Button test action changed.
        bool scalar = false;  ///< The Scalar test action changed.
        bool vector2 = false; ///< The Vector2 test action changed.
    };

    /// @brief Source, trigger, and value choices for creating a runtime test binding.
    struct BindingCaptureSettings
    {
        BindingSourceMode source = BindingSourceMode::Automatic;                                          ///< Source class recorded by capture.
        GameWIP::Action::Types::Binding::Gesture gesture = GameWIP::Action::Types::Binding::Press{};      ///< Gesture assigned to the source.
        GameWIP::Action::Types::Binding::AxisThreshold threshold{};                                       ///< Axis condition and hysteresis.
        GameWIP::Action::Types::ActionComponent target = GameWIP::Action::Types::ActionComponent::Scalar; ///< Output component receiving input.
        float scale = 1.0F;                                              ///< Signed contribution for button and threshold sources.
        GameWIP::Action::Types::Binding::ValueSettings valueSettings{};  ///< Continuous-value shaping settings.
        std::optional<GameWIP::Input::Types::ReportingMode> reporting{}; ///< Optional absolute/relative source filter.
    };

    /// @brief Profile edit produced by a successful capture.
    struct AppliedBinding
    {
        GameWIP::Action::Types::Binding::Id id{};        ///< Added binding identity.
        BindingEditMode mode = BindingEditMode::Replace; ///< Whether the target bindings were replaced or extended.
        std::size_t removedBindingCount = 0;             ///< Existing bindings removed by Replace mode.
    };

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

        /// @brief Updates control state without dispatching Action callbacks.
        [[nodiscard]] GameWIP::Status::Types::Result<void> synchronizeInput(
            const GameWIP::Input::Types::Frame &frame,
            std::span<const GameWIP::Input::Types::DeviceInfo> devices);

        /// @brief Captures input and applies it with the supplied binding settings.
        [[nodiscard]] GameWIP::Status::Types::Result<void> beginCapture(
            const GameWIP::Input::Types::Frame &baseline,
            RebindTarget target,
            BindingEditMode editMode,
            BindingCaptureSettings settings = {});

        /// @brief Captures a control for inspection without editing the profile.
        [[nodiscard]] GameWIP::Status::Types::Result<void> beginControlCapture(const GameWIP::Input::Types::Frame &baseline);

        /// @brief Returns a completed control capture before it is bound or discarded.
        [[nodiscard]] const GameWIP::Action::Types::Binding::Captured *capturedControl() const noexcept;

        /// @brief Applies a completed control capture to a test action.
        [[nodiscard]] GameWIP::Status::Types::Result<void> bindCapturedControl(
            RebindTarget target,
            BindingEditMode editMode,
            BindingCaptureSettings settings);

        /// @brief Discards a completed control capture without editing the profile.
        void discardCapturedControl() noexcept;

        /// @brief Consumes the request raised by the runtime rebind action.
        [[nodiscard]] bool takeRebindRequest() noexcept;

        /// @brief Consumes the request raised by the profile-report action.
        [[nodiscard]] bool takeBindingReportRequest() noexcept;

        /// @brief Consumes per-action value-change notifications.
        [[nodiscard]] TestValueChanges takeTestValueChanges() noexcept;

        /// @brief Consumes a completed or interrupted capture notification.
        [[nodiscard]] std::optional<GameWIP::Action::Types::Binding::CaptureState> takeCaptureNotice() noexcept;

        /// @brief Consumes the one-time notice that capture recognized its first input.
        [[nodiscard]] bool takeCaptureProgressNotice() noexcept;

        /// @brief Consumes a pause or resume notice after an incomplete Input frame.
        [[nodiscard]] std::optional<CaptureRecoveryNotice> takeCaptureRecoveryNotice() noexcept;

        /// @brief Consumes the captured selector's initial resolution status.
        [[nodiscard]] std::optional<GameWIP::Action::Types::Binding::Status> takeCaptureBindingStatus() noexcept;

        /// @brief Consumes the profile edit made by a successful capture.
        [[nodiscard]] std::optional<AppliedBinding> takeAppliedBinding() noexcept;

        /// @brief Borrows the profile entries for diagnostics or external persistence.
        [[nodiscard]] std::span<const GameWIP::Action::Types::Binding::Info> bindings() const noexcept;

        /// @brief Returns the latest aggregate value of the test action.
        [[nodiscard]] const GameWIP::Action::Types::ActionState *buttonTestState() const noexcept;
        [[nodiscard]] const GameWIP::Action::Types::ActionState *scalarTestState() const noexcept;
        [[nodiscard]] const GameWIP::Action::Types::ActionState *vector2TestState() const noexcept;

        /// @brief Returns the current resolution status for one binding.
        [[nodiscard]] GameWIP::Action::Types::Binding::Status bindingStatus(GameWIP::Action::Types::Binding::Id binding) const noexcept;

        /// @brief Reports whether an action requested runtime exit.
        [[nodiscard]] bool exitRequested() const noexcept
        {
            return exitRequested_;
        }

    private:
        static void onExitTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &) noexcept;
        static void onCaptureCancelActivated(void *userData, const GameWIP::Action::Types::StateEvent &) noexcept;
        static void onRebindActivated(void *userData, const GameWIP::Action::Types::StateEvent &) noexcept;
        static void onBindingReportActivated(void *userData, const GameWIP::Action::Types::StateEvent &) noexcept;
        static void onTestTriggered(void *userData, const GameWIP::Action::Types::Binding::TriggerEvent &) noexcept;
        static void onTestValueChanged(void *userData, const GameWIP::Action::Types::ValueChangeEvent &) noexcept;

        [[nodiscard]] GameWIP::Status::Types::Result<void> updateProcessor(
            const GameWIP::Input::Types::Frame &frame,
            std::span<const GameWIP::Input::Types::DeviceInfo> devices,
            GameWIP::Action::Types::Seconds elapsed,
            bool dispatchCallbacks);
        [[nodiscard]] GameWIP::Status::Types::Result<void> startCapture(
            const GameWIP::Input::Types::Frame &baseline,
            GameWIP::Action::Types::Binding::CaptureOptions options,
            RebindTarget target,
            BindingEditMode editMode,
            BindingCaptureSettings settings,
            bool deferBinding);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyCapturedBinding();
        [[nodiscard]] GameWIP::Status::Types::Result<void> setCaptureContextActive(bool active);
        [[nodiscard]] GameWIP::Status::Types::Result<void> finishCapture(GameWIP::Action::Types::Binding::CaptureState state);

        // Runtime requests
        bool exitRequested_ = false;
        bool rebindRequested_ = false;
        bool bindingReportRequested_ = false;
        TestValueChanges testValueChanges_{};
        bool cancelCaptureRequested_ = false;
        bool suppressCallbacks_ = false;

        // Action evaluation
        GameWIP::Action::Processor processor_{};
        std::unique_ptr<GameWIP::Action::BindingCapture> capture_{};
        GameWIP::Action::Types::ActionId buttonTestAction_{};
        GameWIP::Action::Types::ActionId scalarTestAction_{};
        GameWIP::Action::Types::ActionId vector2TestAction_{};
        GameWIP::Action::Types::ContextId primaryContext_{};
        GameWIP::Action::Types::ContextId captureContext_{};
        RebindTarget captureTarget_ = RebindTarget::ButtonTest;
        BindingEditMode editMode_ = BindingEditMode::Replace;
        BindingCaptureSettings captureSettings_{};
        std::optional<GameWIP::Action::Types::Binding::CaptureState> captureNotice_{};
        std::optional<CaptureRecoveryNotice> captureRecoveryNotice_{};
        std::optional<GameWIP::Action::Types::Binding::Status> captureBindingStatus_{};
        std::optional<AppliedBinding> appliedBinding_{};
        bool captureProgressNotice_ = false;
        bool captureActive_ = false;
        bool captureDeferredBinding_ = false;
        bool capturedControlPending_ = false;
    };
} // namespace GameWIP::Game::Runtime
