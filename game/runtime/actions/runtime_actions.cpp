/// @file runtime_actions.cpp
/// @brief Runtime-owned action definitions, profile editing, and evaluation.

#include "runtime/actions/runtime_actions.h"

#include <new>
#include <string>
#include <string_view>
#include <utility>

namespace GameWIP::Game::Runtime
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Status = GameWIP::Status;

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
            return target == RebindTarget::Exit ? "app.exit" : "app.test";
        }

        [[nodiscard]] bool isTerminalCaptureState(Action::Types::Binding::CaptureState state) noexcept
        {
            using CaptureState = Action::Types::Binding::CaptureState;
            return state == CaptureState::LimitReached || state == CaptureState::Interrupted || state == CaptureState::Cancelled ||
                   state == CaptureState::TimedOut;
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

    void RuntimeActions::onExitActivated(void *userData, const Action::Types::StateEvent &) noexcept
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

    void RuntimeActions::onTestActivated(void *userData, const Action::Types::StateEvent &) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            actions->testActivation_ = true;
        }
    }

    void RuntimeActions::onTestValueChanged(void *userData, const Action::Types::ValueChangeEvent &) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr && !actions->suppressCallbacks_)
        {
            actions->testValueChange_ = true;
        }
    }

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
        testActivation_ = false;
        testValueChange_ = false;
        cancelCaptureRequested_ = false;
        suppressCallbacks_ = false;
        capture_.reset();
        captureActive_ = false;
        captureNotice_.reset();
        captureBindingStatus_.reset();
        appliedBinding_.reset();
        captureProgressNotice_ = false;

        // Define runtime contexts and actions; Test intentionally starts unbound.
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
                                .onActivated = &RuntimeActions::onExitActivated,
                            },
                    },
                    {
                        .key = "app.test",
                        .label = "Test action",
                        .kind = ActionKind::Scalar,
                        .callbacks =
                            {
                                .userData = this,
                                .onActivated = &RuntimeActions::onTestActivated,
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

        // Create the frame processor and retain the test action identity.
        auto processor = Action::Processor::create(map.value(), std::move(profile).value());
        if(!processor.ok())
        {
            return Result::failure(processor.status());
        }

        processor_ = std::move(processor).value();
        testAction_ = map.value().findAction("app.test").value_or(Action::Types::ActionId{});
        primaryContext_ = map.value().findContext("primary").value_or(Action::Types::ContextId{});
        captureContext_ = map.value().findContext("capture").value_or(Action::Types::ContextId{});
        if(!primaryContext_.isValid() || !captureContext_.isValid())
        {
            return Result::failure(failure(Code::InvalidData));
        }
        return Result::success();
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Action::Types::Seconds elapsed)
    {
        // The active context determines which callbacks remain available during capture.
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

        if(capture_ == nullptr)
        {
            const auto contextStatus = finishCapture(Action::Types::Binding::CaptureState::Interrupted);
            if(!contextStatus.ok())
            {
                return contextStatus;
            }
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::NotOpen));
        }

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
        if(previousCaptureState == Action::Types::Binding::CaptureState::Waiting && captureState == Action::Types::Binding::CaptureState::Collecting)
        {
            captureProgressNotice_ = true;
        }
        if(captureState == Action::Types::Binding::CaptureState::Captured)
        {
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

    GameWIP::Status::Types::Result<void> RuntimeActions::beginCapture(const Input::Types::Frame &baseline, RebindTarget target, BindingEditMode mode)
    {
        if(captureActive_ || (target != RebindTarget::Exit && target != RebindTarget::Test) ||
           (mode != BindingEditMode::Replace && mode != BindingEditMode::Add))
        {
            return GameWIP::Status::Types::Result<void>::failure(failure(Code::InvalidArgument));
        }

        Action::Types::Binding::CaptureOptions options{};
        options.timeout = kBindingCaptureTimeout;
        if(target == RebindTarget::Exit)
        {
            options.controlKind = Input::Types::ControlKind::Button;
        }

        auto capture = Action::BindingCapture::create(baseline, std::move(options));
        if(!capture.ok())
        {
            return GameWIP::Status::Types::Result<void>::failure(capture.status());
        }

        try
        {
            capture_ = std::make_unique<Action::BindingCapture>(std::move(capture).value());
            const auto contextStatus = setCaptureContextActive(true);
            if(!contextStatus.ok())
            {
                capture_.reset();
                return GameWIP::Status::Types::Result<void>::failure(contextStatus.status());
            }

            captureTarget_ = target;
            editMode_ = mode;
            captureActive_ = true;
            cancelCaptureRequested_ = false;
            captureNotice_.reset();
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

    bool RuntimeActions::takeRebindRequest() noexcept
    {
        return std::exchange(rebindRequested_, false);
    }

    bool RuntimeActions::takeBindingReportRequest() noexcept
    {
        return std::exchange(bindingReportRequested_, false);
    }

    bool RuntimeActions::takeTestActivation() noexcept
    {
        return std::exchange(testActivation_, false);
    }

    bool RuntimeActions::takeTestValueChange() noexcept
    {
        return std::exchange(testValueChange_, false);
    }

    std::optional<Action::Types::Binding::CaptureState> RuntimeActions::takeCaptureNotice() noexcept
    {
        return std::exchange(captureNotice_, std::nullopt);
    }

    bool RuntimeActions::takeCaptureProgressNotice() noexcept
    {
        return std::exchange(captureProgressNotice_, false);
    }

    std::optional<Action::Types::Binding::Status> RuntimeActions::takeCaptureBindingStatus() noexcept
    {
        return std::exchange(captureBindingStatus_, std::nullopt);
    }

    std::optional<AppliedBinding> RuntimeActions::takeAppliedBinding() noexcept
    {
        return std::exchange(appliedBinding_, std::nullopt);
    }

    std::span<const Action::Types::Binding::Info> RuntimeActions::bindings() const noexcept
    {
        return processor_.profile().bindings();
    }

    const Action::Types::ActionState *RuntimeActions::testActionState() const noexcept
    {
        return processor_.state(testAction_);
    }

    Action::Types::Binding::Status RuntimeActions::bindingStatus(Action::Types::Binding::Id binding) const noexcept
    {
        return processor_.bindingStatus(binding);
    }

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

            // Convert the captured source into the editable Action representation.
            if(const auto *chord = std::get_if<Action::Types::Binding::CapturedChord>(&captured->source); chord != nullptr)
            {
                definition.source = Action::Types::Binding::Chord{
                    .controls = chord->controls,
                    .gesture = Action::Types::Binding::Press{},
                    .target = Action::Types::ActionComponent::Scalar,
                };
            }
            else if(const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured->source); value != nullptr)
            {
                if(captureTarget_ != RebindTarget::Test)
                {
                    return GameWIP::Status::Types::Result<void>::failure(failure(Code::Unsupported));
                }

                definition.source = Action::Types::Binding::Value{
                    .control = value->control,
                    .sourceComponent = value->component,
                    .target = Action::Types::ActionComponent::Scalar,
                };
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
