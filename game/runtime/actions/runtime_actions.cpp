/// @file runtime_actions.cpp
/// @brief Runtime-owned action definitions, profile editing, and evaluation.

#include "runtime/actions/runtime_actions.h"

#include "runtime/logging.h"

#include "logger/logging.h"

#include <cmath>
#include <new>
#include <string>
#include <string_view>
#include <utility>

namespace GameWIP::Game::Runtime
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Status = GameWIP::Status;
    namespace Logger = GameWIP::Logger;
    using LogArea = GameWIP::Game::Logging::Area;

    namespace
    {
        using Code = Status::Types::Code;
        using Result = Status::Types::Result<void>;

        inline constexpr Action::Types::Seconds kBindingCaptureTimeout{30.0F};

        [[nodiscard]] Status::Types::Status failure(Code code) noexcept
        {
            return Status::Types::Status(code);
        }

        [[nodiscard]] std::string_view actionKey(RebindTarget target) noexcept
        {
            switch(target)
            {
            case RebindTarget::ButtonTest:
                return "test.button";
            case RebindTarget::ScalarTest:
                return "test.scalar";
            case RebindTarget::Vector2Test:
                return "test.vector2";
            }
            return {};
        }

        [[nodiscard]] bool isTestTarget(RebindTarget target) noexcept
        {
            return target == RebindTarget::ButtonTest || target == RebindTarget::ScalarTest || target == RebindTarget::Vector2Test;
        }

        [[nodiscard]] bool isTerminalCaptureState(Action::Types::Binding::CaptureState state) noexcept
        {
            using CaptureState = Action::Types::Binding::CaptureState;
            return state == CaptureState::LimitReached || state == CaptureState::Interrupted || state == CaptureState::Cancelled ||
                   state == CaptureState::TimedOut;
        }

        [[nodiscard]] std::string_view triggerName(Action::Types::Binding::TriggerKind trigger) noexcept
        {
            using TriggerKind = Action::Types::Binding::TriggerKind;
            switch(trigger)
            {
            case TriggerKind::Press:
                return "press";
            case TriggerKind::Release:
                return "release";
            case TriggerKind::Hold:
                return "hold";
            case TriggerKind::Tap:
                return "tap";
            case TriggerKind::Repeat:
                return "repeat";
            case TriggerKind::ValueChanged:
                return "value changed";
            case TriggerKind::Text:
                return "text";
            }
            return "unknown";
        }

        class CallbackSuppressionGuard final
        {
        public:
            CallbackSuppressionGuard(bool &suppressed, bool suppress) noexcept
                : suppressed_(suppressed)
                , previous_(suppressed)
            {
                suppressed_ = suppress;
            }

            ~CallbackSuppressionGuard()
            {
                suppressed_ = previous_;
            }

        private:
            bool &suppressed_;
            bool previous_;
        };
    } // namespace

    // ------------------------------------------------------------
    // Action callbacks
    // ------------------------------------------------------------

    void RuntimeActions::onExitTriggered(void *userData, const Action::Types::Binding::TriggerEvent &) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            actions->exitRequested_ = true;
        }
    }

    void RuntimeActions::onCaptureCancelActivated(void *userData, const Action::Types::StateEvent &) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            actions->cancelCaptureRequested_ = true;
        }
    }

    void RuntimeActions::onRebindActivated(void *userData, const Action::Types::StateEvent &) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            actions->rebindRequested_ = true;
        }
    }

    void RuntimeActions::onBindingReportActivated(void *userData, const Action::Types::StateEvent &) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            actions->bindingReportRequested_ = true;
        }
    }

    void RuntimeActions::onTestTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            const std::string_view actionName = event.action == actions->buttonTestAction_   ? "Button test"
                                                : event.action == actions->scalarTestAction_ ? "Scalar test"
                                                                                             : "Vector2 test";
            Logger::trace(
                LogArea::Runtime,
                "{} trigger: {} (binding #{}, active={})",
                actionName,
                triggerName(event.trigger),
                event.binding.value,
                event.active);
        }
    }

    void RuntimeActions::onTestValueChanged(void *userData, const Action::Types::ValueChangeEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            if(event.action == actions->buttonTestAction_)
            {
                actions->testValueChanges_.button = true;
            }
            else if(event.action == actions->vector2TestAction_)
            {
                actions->testValueChanges_.vector2 = true;
            }
            else if(event.action == actions->scalarTestAction_)
            {
                actions->testValueChanges_.scalar = true;
            }
        }
    }

    // ------------------------------------------------------------
    // Map and processor initialization
    // ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> RuntimeActions::initialize()
    {
        using ActionKind = Action::Types::ActionKind;
        using Chord = Action::Types::Binding::Chord;
        using ContextMode = Action::Types::ContextMode;
        using Press = Action::Types::Binding::Press;
        // Reset requests and any prior capture before rebuilding the map.
        exitRequested_ = false;
        rebindRequested_ = false;
        bindingReportRequested_ = false;
        testValueChanges_ = {};
        cancelCaptureRequested_ = false;
        suppressCallbacks_ = false;
        capture_.reset();
        captureActive_ = false;
        captureNotice_.reset();
        captureRecoveryNotice_.reset();
        captureBindingStatus_.reset();
        appliedBinding_.reset();
        captureProgressNotice_ = false;

        // Define fixed runtime shortcuts and the unbound test actions.
        Action::MapDefinition definition{
            .contexts =
                {
                    {
                        .key = "primary",
                        .label = "Primary",
                        .priority = 0,
                        .mode = ContextMode::Overlay,
                        .activeByDefault = true,
                    },
                    {
                        .key = "capture",
                        .label = "Binding capture",
                        .priority = 100,
                        .mode = ContextMode::Exclusive,
                        .activeByDefault = false,
                    },
                },
            .actions =
                {
                    {
                        .key = "app.exit",
                        .label = "Exit",
                        .kind = ActionKind::Button,
                        .callbacks =
                            {
                                .userData = this,
                                .onTriggered = &RuntimeActions::onExitTriggered,
                            },
                    },
                    {
                        .key = "test.button",
                        .label = "Button test",
                        .kind = ActionKind::Button,
                        .callbacks =
                            {
                                .userData = this,
                                .onTriggered = &RuntimeActions::onTestTriggered,
                                .onValueChanged = &RuntimeActions::onTestValueChanged,
                            },
                    },
                    {
                        .key = "test.scalar",
                        .label = "Scalar test",
                        .kind = ActionKind::Scalar,
                        .callbacks =
                            {
                                .userData = this,
                                .onTriggered = &RuntimeActions::onTestTriggered,
                                .onValueChanged = &RuntimeActions::onTestValueChanged,
                            },
                    },
                    {
                        .key = "test.vector2",
                        .label = "Vector2 test",
                        .kind = ActionKind::Vector2,
                        .callbacks =
                            {
                                .userData = this,
                                .onTriggered = &RuntimeActions::onTestTriggered,
                                .onValueChanged = &RuntimeActions::onTestValueChanged,
                            },
                    },
                    {
                        .key = "app.rebind",
                        .label = "Rebind action",
                        .kind = ActionKind::Button,
                        .callbacks =
                            {
                                .userData = this,
                                .onActivated = &RuntimeActions::onRebindActivated,
                            },
                    },
                    {
                        .key = "app.logBindings",
                        .label = "Log bindings",
                        .kind = ActionKind::Button,
                        .callbacks =
                            {
                                .userData = this,
                                .onActivated = &RuntimeActions::onBindingReportActivated,
                            },
                    },
                    {
                        .key = "app.cancelCapture",
                        .label = "Cancel binding capture",
                        .kind = ActionKind::Button,
                        .callbacks =
                            {
                                .userData = this,
                                .onActivated = &RuntimeActions::onCaptureCancelActivated,
                            },
                        .allowedContexts = {"capture"},
                    },
                },
            .bindings =
                {
                    {
                        .actionKey = "app.exit",
                        .contextKey = "primary",
                        .source =
                            Chord{
                                .controls = {Action::Standard::Key::Escape},
                                .gesture = Press{},
                            },
                    },
                    {
                        .actionKey = "app.rebind",
                        .contextKey = "primary",
                        .source =
                            Chord{
                                .controls = {Action::Standard::Key::F2},
                                .gesture = Press{},
                            },
                    },
                    {
                        .actionKey = "app.logBindings",
                        .contextKey = "primary",
                        .source =
                            Chord{
                                .controls = {Action::Standard::Key::Enter},
                                .gesture = Press{},
                            },
                    },
                    {
                        .actionKey = "app.cancelCapture",
                        .contextKey = "capture",
                        .source =
                            Chord{
                                .controls = {Action::Standard::Key::Escape},
                                .gesture = Press{},
                            },
                    },
                },
        };

        // Create the immutable map and its editable default profile.
        auto map = Action::Map::create(std::move(definition));
        if(!map.ok())
        {
            return Result::failure(map.status());
        }

        auto profile = map.value().makeDefaultProfile();
        if(!profile.ok())
        {
            return Result::failure(profile.status());
        }

        // Create the frame processor and retain the test action identities.
        auto processor = Action::Processor::create(map.value(), std::move(profile).value());
        if(!processor.ok())
        {
            return Result::failure(processor.status());
        }

        processor_ = std::move(processor).value();
        buttonTestAction_ = map.value().findAction("test.button").value_or(Action::Types::ActionId{});
        scalarTestAction_ = map.value().findAction("test.scalar").value_or(Action::Types::ActionId{});
        vector2TestAction_ = map.value().findAction("test.vector2").value_or(Action::Types::ActionId{});
        primaryContext_ = map.value().findContext("primary").value_or(Action::Types::ContextId{});
        captureContext_ = map.value().findContext("capture").value_or(Action::Types::ContextId{});
        if(!buttonTestAction_.isValid() || !scalarTestAction_.isValid() || !vector2TestAction_.isValid() || !primaryContext_.isValid() ||
           !captureContext_.isValid())
        {
            return Result::failure(failure(Code::InvalidData));
        }
        return Result::success();
    }

    // ------------------------------------------------------------
    // Frame evaluation and capture lifecycle
    // ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> RuntimeActions::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Action::Types::Seconds elapsed)
    {
        // Evaluate the frame under the current context before advancing capture.
        auto actionUpdate = updateProcessor(frame, devices, elapsed, true);
        if(!actionUpdate.ok())
        {
            if(captureActive_)
            {
                const auto contextStatus = finishCapture(Action::Types::Binding::CaptureState::Interrupted);
                if(!contextStatus.ok())
                {
                    return contextStatus;
                }
            }
            return actionUpdate;
        }
        if(!captureActive_)
        {
            return GameWIP::Status::Types::Result<void>::success();
        }

        // Treat cancellation and invalid capture state as terminal outcomes.
        if(capture_ == nullptr)
        {
            const auto contextStatus = finishCapture(Action::Types::Binding::CaptureState::Interrupted);
            if(!contextStatus.ok())
            {
                return contextStatus;
            }
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::NotOpen));
        }

        // Update the capture and publish the resulting profile when complete.
        if(cancelCaptureRequested_)
        {
            capture_->cancel();
            return finishCapture(Action::Types::Binding::CaptureState::Cancelled);
        }

        const Action::Types::Binding::CaptureState previousCaptureState = capture_->state();
        auto captureUpdate = capture_->update(frame, devices, elapsed);
        if(!captureUpdate.ok())
        {
            const auto contextStatus = finishCapture(Action::Types::Binding::CaptureState::Interrupted);
            if(!contextStatus.ok())
            {
                return contextStatus;
            }
            return GameWIP::Status::Types::Result<void>::failure(captureUpdate.status());
        }

        const Action::Types::Binding::CaptureState captureState = captureUpdate.value();
        if(previousCaptureState != Action::Types::Binding::CaptureState::Resynchronizing &&
           captureState == Action::Types::Binding::CaptureState::Resynchronizing)
        {
            captureRecoveryNotice_ = CaptureRecoveryNotice::Paused;
        }
        else if(
            previousCaptureState == Action::Types::Binding::CaptureState::Resynchronizing &&
            captureState != Action::Types::Binding::CaptureState::Resynchronizing)
        {
            captureRecoveryNotice_ = CaptureRecoveryNotice::Resumed;
        }
        if((previousCaptureState == Action::Types::Binding::CaptureState::Waiting ||
            previousCaptureState == Action::Types::Binding::CaptureState::Resynchronizing) &&
           captureState == Action::Types::Binding::CaptureState::Collecting)
        {
            captureProgressNotice_ = true;
        }
        if(captureState == Action::Types::Binding::CaptureState::Captured)
        {
            if(captureDeferredBinding_)
            {
                captureDeferredBinding_ = false;
                capturedControlPending_ = capture_ != nullptr && capture_->result() != nullptr;
                if(!capturedControlPending_)
                {
                    const auto contextStatus = finishCapture(Action::Types::Binding::CaptureState::Interrupted);
                    if(!contextStatus.ok())
                    {
                        return contextStatus;
                    }
                    return GameWIP::Status::Types::Result<void>::failure(failure(Code::InvalidData));
                }
                return finishCapture(captureState);
            }

            const auto applyStatus = applyCapturedBinding();
            if(!applyStatus.ok())
            {
                const auto contextStatus = finishCapture(Action::Types::Binding::CaptureState::Interrupted);
                if(!contextStatus.ok())
                {
                    return contextStatus;
                }
                return applyStatus;
            }
            return finishCapture(captureState);
        }
        else if(isTerminalCaptureState(captureState))
        {
            return finishCapture(captureState);
        }

        return GameWIP::Status::Types::Result<void>::success();
    }

    // ------------------------------------------------------------
    // Capture context and processor control
    // ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> RuntimeActions::synchronizeInput(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices)
    {
        if(captureActive_)
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::ResourceBusy));
        }

        return updateProcessor(frame, devices, Action::Types::Seconds{}, false);
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::setCaptureContextActive(bool active)
    {
        if(active)
        {
            const auto captureStatus = processor_.setContextActive(captureContext_, true);
            if(!captureStatus.ok())
            {
                return GameWIP::Status::Types::Result<void>::failure(captureStatus.status());
            }

            const auto primaryStatus = processor_.setContextActive(primaryContext_, false);
            if(!primaryStatus.ok())
            {
                static_cast<void>(processor_.setContextActive(captureContext_, false));
                return GameWIP::Status::Types::Result<void>::failure(primaryStatus.status());
            }
            return GameWIP::Status::Types::Result<void>::success();
        }

        const auto primaryStatus = processor_.setContextActive(primaryContext_, true);
        if(!primaryStatus.ok())
        {
            return GameWIP::Status::Types::Result<void>::failure(primaryStatus.status());
        }

        const auto captureStatus = processor_.setContextActive(captureContext_, false);
        if(!captureStatus.ok())
        {
            static_cast<void>(processor_.setContextActive(primaryContext_, false));
            return GameWIP::Status::Types::Result<void>::failure(captureStatus.status());
        }
        return GameWIP::Status::Types::Result<void>::success();
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::finishCapture(Action::Types::Binding::CaptureState state)
    {
        captureNotice_ = state;
        captureActive_ = false;
        cancelCaptureRequested_ = false;
        captureDeferredBinding_ = false;
        if(state != Action::Types::Binding::CaptureState::Captured || !capturedControlPending_)
        {
            capture_.reset();
        }

        return setCaptureContextActive(false);
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::updateProcessor(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Action::Types::Seconds elapsed,
        bool dispatchCallbacks)
    {
        CallbackSuppressionGuard callbackGuard(suppressCallbacks_, !dispatchCallbacks);
        return processor_.update(frame, devices, elapsed);
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::beginCapture(
        const Input::Types::Frame &baseline,
        RebindTarget target,
        BindingEditMode editMode,
        BindingCaptureSettings settings)
    {
        using CaptureMode = Action::Types::Binding::CaptureMode;
        using SourceMode = BindingSourceMode;
        if(captureActive_ || capturedControlPending_ || !isTestTarget(target) ||
           (editMode != BindingEditMode::Replace && editMode != BindingEditMode::Add) || settings.source > SourceMode::ContinuousValue ||
           (target == RebindTarget::ButtonTest && settings.source == SourceMode::ContinuousValue) || !std::isfinite(settings.scale) ||
           ((target == RebindTarget::ButtonTest || target == RebindTarget::ScalarTest) &&
            settings.target != Action::Types::ActionComponent::Scalar) ||
           (target == RebindTarget::Vector2Test && settings.target == Action::Types::ActionComponent::Scalar))
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::InvalidArgument));
        }

        // Configure filters from the selected source and target.
        Action::Types::Binding::CaptureOptions options{};
        options.timeout = kBindingCaptureTimeout;
        if(settings.source == SourceMode::Chord)
        {
            options.mode = CaptureMode::Chord;
        }
        else if(settings.source == SourceMode::AxisThreshold || settings.source == SourceMode::ContinuousValue)
        {
            options.mode = CaptureMode::Numeric;
        }
        if(settings.source == SourceMode::AxisThreshold)
        {
            options.reporting = Input::Types::ReportingMode::Absolute;
            options.controlKind = Input::Types::ControlKind::Axis;
        }
        else if(settings.source == SourceMode::ContinuousValue)
        {
            options.reporting = settings.reporting;
        }
        // Chord mode accepts discrete buttons and switches without narrowing by control class.

        return startCapture(baseline, std::move(options), target, editMode, std::move(settings), false);
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::beginControlCapture(const Input::Types::Frame &baseline)
    {
        Action::Types::Binding::CaptureOptions options{};
        options.timeout = kBindingCaptureTimeout;
        return startCapture(baseline, std::move(options), RebindTarget::ButtonTest, BindingEditMode::Replace, {}, true);
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::startCapture(
        const Input::Types::Frame &baseline,
        Action::Types::Binding::CaptureOptions options,
        RebindTarget target,
        BindingEditMode editMode,
        BindingCaptureSettings settings,
        bool deferBinding)
    {
        if(captureActive_ || capturedControlPending_)
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::ResourceBusy));
        }

        auto capture = Action::BindingCapture::create(baseline, std::move(options));
        if(!capture.ok())
        {
            return GameWIP::Status::Types::Result<void>::failure(capture.status());
        }

        try
        {
            // Enter the capture context before retaining the new capture state.
            capture_ = std::make_unique<Action::BindingCapture>(std::move(capture).value());
            const auto contextStatus = setCaptureContextActive(true);
            if(!contextStatus.ok())
            {
                capture_.reset();
                return GameWIP::Status::Types::Result<void>::failure(contextStatus.status());
            }

            captureTarget_ = target;
            editMode_ = editMode;
            captureSettings_ = std::move(settings);
            captureDeferredBinding_ = deferBinding;
            captureActive_ = true;
            cancelCaptureRequested_ = false;
            capturedControlPending_ = false;
            captureNotice_.reset();
            captureRecoveryNotice_.reset();
            captureBindingStatus_.reset();
            appliedBinding_.reset();
            captureProgressNotice_ = false;
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::OutOfMemory));
        }
    }

    // ------------------------------------------------------------
    // Runtime requests and profile queries
    // ------------------------------------------------------------

    bool RuntimeActions::takeRebindRequest() noexcept
    {
        return std::exchange(rebindRequested_, false);
    }

    bool RuntimeActions::takeBindingReportRequest() noexcept
    {
        return std::exchange(bindingReportRequested_, false);
    }

    TestValueChanges RuntimeActions::takeTestValueChanges() noexcept
    {
        return std::exchange(testValueChanges_, {});
    }

    std::optional<Action::Types::Binding::CaptureState> RuntimeActions::takeCaptureNotice() noexcept
    {
        return std::exchange(captureNotice_, std::nullopt);
    }

    bool RuntimeActions::takeCaptureProgressNotice() noexcept
    {
        return std::exchange(captureProgressNotice_, false);
    }

    std::optional<CaptureRecoveryNotice> RuntimeActions::takeCaptureRecoveryNotice() noexcept
    {
        return std::exchange(captureRecoveryNotice_, std::nullopt);
    }

    std::optional<Action::Types::Binding::Status> RuntimeActions::takeCaptureBindingStatus() noexcept
    {
        return std::exchange(captureBindingStatus_, std::nullopt);
    }

    std::optional<AppliedBinding> RuntimeActions::takeAppliedBinding() noexcept
    {
        return std::exchange(appliedBinding_, std::nullopt);
    }

    const Action::Types::Binding::Captured *RuntimeActions::capturedControl() const noexcept
    {
        return capturedControlPending_ && capture_ != nullptr ? capture_->result() : nullptr;
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::bindCapturedControl(
        RebindTarget target,
        BindingEditMode editMode,
        BindingCaptureSettings settings)
    {
        using SourceMode = BindingSourceMode;
        const Action::Types::Binding::Captured *captured = capturedControl();
        const bool capturedChord = captured != nullptr && std::holds_alternative<Action::Types::Binding::CapturedChord>(captured->source);
        const auto *capturedValue = captured == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&captured->source);
        const bool validSource = capturedChord ? settings.source == SourceMode::Chord
                                               : capturedValue != nullptr && ((settings.source == SourceMode::AxisThreshold &&
                                                                               capturedValue->reporting == Input::Types::ReportingMode::Absolute) ||
                                                                              settings.source == SourceMode::ContinuousValue);
        if(captured == nullptr || !isTestTarget(target) || (editMode != BindingEditMode::Replace && editMode != BindingEditMode::Add) ||
           !validSource || (target == RebindTarget::ButtonTest && settings.source == SourceMode::ContinuousValue) || !std::isfinite(settings.scale) ||
           ((target == RebindTarget::ButtonTest || target == RebindTarget::ScalarTest) &&
            settings.target != Action::Types::ActionComponent::Scalar) ||
           (target == RebindTarget::Vector2Test && settings.target == Action::Types::ActionComponent::Scalar))
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::InvalidArgument));
        }

        captureTarget_ = target;
        editMode_ = editMode;
        captureSettings_ = std::move(settings);
        const auto bindStatus = applyCapturedBinding();
        if(!bindStatus.ok())
        {
            return bindStatus;
        }

        capture_.reset();
        capturedControlPending_ = false;
        captureNotice_ = Action::Types::Binding::CaptureState::Captured;
        return GameWIP::Status::Types::Result<void>::success();
    }

    void RuntimeActions::discardCapturedControl() noexcept
    {
        if(!capturedControlPending_)
        {
            return;
        }

        capture_.reset();
        capturedControlPending_ = false;
        captureNotice_.reset();
        captureProgressNotice_ = false;
        captureRecoveryNotice_.reset();
        captureBindingStatus_.reset();
        appliedBinding_.reset();
    }

    std::span<const Action::Types::Binding::Info> RuntimeActions::bindings() const noexcept
    {
        return processor_.profile().bindings();
    }

    const Action::Types::ActionState *RuntimeActions::buttonTestState() const noexcept
    {
        return processor_.state(buttonTestAction_);
    }

    const Action::Types::ActionState *RuntimeActions::scalarTestState() const noexcept
    {
        return processor_.state(scalarTestAction_);
    }

    const Action::Types::ActionState *RuntimeActions::vector2TestState() const noexcept
    {
        return processor_.state(vector2TestAction_);
    }

    Action::Types::Binding::Status RuntimeActions::bindingStatus(Action::Types::Binding::Id binding) const noexcept
    {
        return processor_.bindingStatus(binding);
    }

    // ------------------------------------------------------------
    // Captured profile edits
    // ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> RuntimeActions::applyCapturedBinding()
    {
        const Action::Types::Binding::Captured *captured = capture_ == nullptr ? nullptr : capture_->result();
        if(captured == nullptr)
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::InvalidArgument));
        }

        try
        {
            Action::Types::Binding::Definition definition{
                .actionKey = std::string(actionKey(captureTarget_)),
                .contextKey = "primary",
            };

            // Convert the captured input into the configured binding source.
            if(const auto *chord = std::get_if<Action::Types::Binding::CapturedChord>(&captured->source); chord != nullptr)
            {
                if(captureSettings_.source == BindingSourceMode::AxisThreshold || captureSettings_.source == BindingSourceMode::ContinuousValue)
                {
                    return GameWIP::Status::Types::Result<void>::failure(failure(Code::InvalidData));
                }

                definition.source = Action::Types::Binding::Chord{
                    .controls = chord->controls,
                    .gesture = captureSettings_.gesture,
                    .target = captureSettings_.target,
                    .scale = captureSettings_.scale,
                };
            }
            else if(const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured->source); value != nullptr)
            {
                if(captureSettings_.source == BindingSourceMode::Chord ||
                   (captureTarget_ == RebindTarget::ButtonTest && captureSettings_.source != BindingSourceMode::AxisThreshold))
                {
                    return GameWIP::Status::Types::Result<void>::failure(failure(Code::Unsupported));
                }

                if(captureSettings_.source == BindingSourceMode::AxisThreshold)
                {
                    if(value->reporting != Input::Types::ReportingMode::Absolute)
                    {
                        return GameWIP::Status::Types::Result<void>::failure(failure(Code::Unsupported));
                    }

                    Action::Types::Binding::AxisThreshold threshold = captureSettings_.threshold;
                    threshold.component = value->component;
                    definition.source = Action::Types::Binding::Threshold{
                        .control = value->control,
                        .threshold = threshold,
                        .gesture = captureSettings_.gesture,
                        .target = captureSettings_.target,
                        .scale = captureSettings_.scale,
                    };
                }
                else
                {
                    definition.source = Action::Types::Binding::Value{
                        .control = value->control,
                        .sourceComponent = value->component,
                        .target = captureSettings_.target,
                        .settings = captureSettings_.valueSettings,
                    };
                }
            }
            else
            {
                return GameWIP::Status::Types::Result<void>::failure(failure(Code::Unsupported));
            }

            // Edit a copy so a failed binding or processor update leaves the live profile intact.
            Action::Profile profile = processor_.profile();
            const std::string_view targetKey = actionKey(captureTarget_);
            std::size_t removedBindingCount = 0;
            if(editMode_ == BindingEditMode::Replace)
            {
                for(std::size_t index = profile.bindings().size(); index > 0; --index)
                {
                    const Action::Types::Binding::Info &binding = profile.bindings()[index - 1];
                    if(binding.definition.actionKey == targetKey)
                    {
                        const auto removeStatus = profile.removeBinding(binding.id);
                        if(!removeStatus.ok())
                        {
                            return GameWIP::Status::Types::Result<void>::failure(removeStatus.status());
                        }
                        ++removedBindingCount;
                    }
                }
            }

            auto addStatus = profile.addBinding(std::move(definition));
            if(!addStatus.ok())
            {
                return GameWIP::Status::Types::Result<void>::failure(addStatus.status());
            }

            auto applyStatus = processor_.applyProfile(std::move(profile));
            if(applyStatus.ok())
            {
                captureBindingStatus_ = captured->status;
                appliedBinding_ = AppliedBinding{
                    .id = addStatus.value(),
                    .mode = editMode_,
                    .removedBindingCount = removedBindingCount,
                };
            }
            return applyStatus;
        }
        catch(const std::bad_alloc &)
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Game::Runtime
