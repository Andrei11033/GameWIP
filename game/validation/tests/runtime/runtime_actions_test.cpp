/// @file runtime_actions_test.cpp
/// @brief Verifies runtime binding capture, profile edits, and action evaluation.

#include "runtime/actions/runtime_actions.h"

#include "input/standard.h"
#include "input/synthetic.h"
#include "status/result.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"
#include "validation/tests/registry.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <variant>

namespace
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Runtime = GameWIP::Game::Runtime;
    namespace TestSupport = GameWIP::TestSupport;
    namespace RunnerHelpers = GameWIP::Test::Internal::RunnerHelpers;

    struct InputFixture
    {
        // Input session and synthetic producer
        Input::System system{};
        Input::Synthetic::Source source{};
        Input::Types::Frame frame{};

        // Runtime control identity
        Input::Types::ElementId escape{};
        Input::Types::ElementId f2{};
        Input::Types::ElementId enter{};
        Input::Types::ElementId axis{};
        Input::Types::ElementId axisY{};
        Input::Types::ElementId relativeAxis{};

        ~InputFixture()
        {
            static_cast<void>(source.detach());
            static_cast<void>(system.close());
        }

        [[nodiscard]] bool start()
        {
            Input::Types::Configuration configuration{};
            configuration.enabledBackends.emplace();
            configuration.captureDeviceStates = false;
            if(!system.open(configuration).ok() || !source.attach(system).ok())
            {
                return false;
            }

            const Input::Types::SyntheticDeviceDescription description{
                .name = "Runtime Action Test Device",
                .persistentKey = "runtime-action-test-device",
                .elements =
                    {
                        {
                            .name = "Escape",
                            .persistentKey = "key-escape",
                            .identity = {.standard = Input::Standard::Key::Escape},
                            .categories = Input::Types::ControlCategory::Key,
                            .controlKind = Input::Types::ControlKind::Button,
                            .kind = Input::Types::ValueKind::Boolean,
                        },
                        {
                            .name = "F2",
                            .persistentKey = "key-f2",
                            .identity = {.standard = Input::Standard::Key::F2},
                            .categories = Input::Types::ControlCategory::Key,
                            .controlKind = Input::Types::ControlKind::Button,
                            .kind = Input::Types::ValueKind::Boolean,
                        },
                        {
                            .name = "Enter",
                            .persistentKey = "key-enter",
                            .identity = {.standard = Input::Standard::Key::Enter},
                            .categories = Input::Types::ControlCategory::Key,
                            .controlKind = Input::Types::ControlKind::Button,
                            .kind = Input::Types::ValueKind::Boolean,
                        },
                        {
                            .name = "Axis",
                            .persistentKey = "axis",
                            .identity = {.standard = Input::Standard::Gamepad::LeftTrigger},
                            .categories = Input::Types::ControlCategory::Axis,
                            .controlKind = Input::Types::ControlKind::Axis,
                            .kind = Input::Types::ValueKind::Float32,
                            .reporting = Input::Types::ReportingMode::Absolute,
                            .components =
                                {{.index = 0,
                                  .name = "Axis",
                                  .numeric =
                                      {.minimum = Input::Types::Scalar{0.0F},
                                       .maximum = Input::Types::Scalar{1.0F},
                                       .neutral = Input::Types::Scalar{0.0F}}}},
                        },
                        {
                            .name = "Second axis",
                            .persistentKey = "axis-y",
                            .categories = Input::Types::ControlCategory::Axis,
                            .controlKind = Input::Types::ControlKind::Axis,
                            .kind = Input::Types::ValueKind::Float32,
                            .components =
                                {{.index = 0,
                                  .name = "Axis",
                                  .numeric =
                                      {.minimum = Input::Types::Scalar{-1.0F},
                                       .maximum = Input::Types::Scalar{1.0F},
                                       .neutral = Input::Types::Scalar{0.0F}}}},
                        },
                        {
                            .name = "Relative numeric control",
                            .persistentKey = "relative-numeric-control",
                            .categories = Input::Types::ControlCategory::Wheel,
                            .kind = Input::Types::ValueKind::Float32,
                            .reporting = Input::Types::ReportingMode::Relative,
                        },
                    },
                .identityConfidence = Input::Types::IdentityConfidence::DeviceUnique,
            };

            const auto device = source.addDevice(description);
            if(!device.ok())
            {
                return false;
            }

            const auto element = source.findElement(device.value(), "key-escape");
            if(!element.ok())
            {
                return false;
            }

            escape = element.value();

            const auto f2Element = source.findElement(device.value(), "key-f2");
            const auto enterElement = source.findElement(device.value(), "key-enter");
            const auto axisElement = source.findElement(device.value(), "axis");
            const auto axisYElement = source.findElement(device.value(), "axis-y");
            const auto relativeAxisElement = source.findElement(device.value(), "relative-numeric-control");
            if(!f2Element.ok() || !enterElement.ok() || !axisElement.ok() || !axisYElement.ok() || !relativeAxisElement.ok())
            {
                return false;
            }

            f2 = f2Element.value();
            enter = enterElement.value();
            axis = axisElement.value();
            axisY = axisYElement.value();
            relativeAxis = relativeAxisElement.value();
            return true;
        }

        [[nodiscard]] bool update(
            TestSupport::Context &context,
            Runtime::RuntimeActions &actions,
            Action::Types::Seconds elapsed = Action::Types::Seconds{0.016F})
        {
            const auto capture = system.capture(frame);
            if(!capture.ok())
            {
                static_cast<void>(context.expectEq("Input frame capture succeeds", GameWIP::Status::Types::Code::Success, capture.status().code()));
                return false;
            }

            const auto devices = system.devices();
            if(!devices.ok())
            {
                static_cast<void>(
                    context.expectEq("Input descriptors are available", GameWIP::Status::Types::Code::Success, devices.status().code()));
                return false;
            }

            const auto update = actions.update(frame, devices.value(), elapsed);
            if(!update.ok())
            {
                static_cast<void>(
                    context.expectEq("Action frame processing succeeds", GameWIP::Status::Types::Code::Success, update.status().code()));
                return false;
            }
            return true;
        }

        [[nodiscard]] bool synchronize(TestSupport::Context &context, Runtime::RuntimeActions &actions)
        {
            const auto capture = system.capture(frame);
            if(!capture.ok())
            {
                static_cast<void>(
                    context.expectEq("Input baseline capture succeeds", GameWIP::Status::Types::Code::Success, capture.status().code()));
                return false;
            }

            const auto devices = system.devices();
            if(!devices.ok())
            {
                static_cast<void>(
                    context.expectEq("Input descriptors are available", GameWIP::Status::Types::Code::Success, devices.status().code()));
                return false;
            }

            const auto sync = actions.synchronizeInput(frame, devices.value());
            if(!sync.ok())
            {
                static_cast<void>(
                    context.expectEq("Action input synchronization succeeds", GameWIP::Status::Types::Code::Success, sync.status().code()));
                return false;
            }
            return true;
        }
    };

    [[nodiscard]] bool updateFrame(
        TestSupport::Context &context,
        InputFixture &input,
        Runtime::RuntimeActions &actions,
        Action::Types::Seconds elapsed = Action::Types::Seconds{0.016F})
    {
        return input.update(context, actions, elapsed);
    }

    [[nodiscard]] std::size_t bindingCount(const Runtime::RuntimeActions &actions, std::string_view actionKey)
    {
        std::size_t count = 0;
        for(const Action::Types::Binding::Info &binding : actions.bindings())
        {
            count += binding.definition.actionKey == actionKey ? 1U : 0U;
        }
        return count;
    }

    [[nodiscard]] std::string_view testActionKey(Runtime::RebindTarget target)
    {
        switch(target)
        {
        case Runtime::RebindTarget::ButtonTest:
            return "test.button";
        case Runtime::RebindTarget::ScalarTest:
            return "test.scalar";
        case Runtime::RebindTarget::Vector2Test:
            return "test.vector2";
        }
        return {};
    }

    [[nodiscard]] bool captureControl(
        TestSupport::Context &context,
        InputFixture &input,
        Runtime::RuntimeActions &actions,
        Input::Types::ElementId control,
        Runtime::RebindTarget target,
        Runtime::BindingEditMode mode)
    {
        const std::string_view actionKey = testActionKey(target);
        const std::size_t initialBindingCount = bindingCount(actions, actionKey);
        Runtime::BindingCaptureSettings settings{
            .source = Runtime::BindingSourceMode::Chord,
            .target = target == Runtime::RebindTarget::Vector2Test ? Action::Types::ActionComponent::X : Action::Types::ActionComponent::Scalar,
        };
        if(!context.expectTrue("binding capture starts from the current frame", actions.beginCapture(input.frame, target, mode, settings).ok()))
        {
            return false;
        }
        if(!context.expectTrue("capture press publishes", input.source.setAbsoluteValue(control, true).ok()) || !updateFrame(context, input, actions))
        {
            return false;
        }
        if(!context.expectTrue("capture reports its first detected input", actions.takeCaptureProgressNotice()))
        {
            return false;
        }
        if(!context.expectTrue("capture release publishes", input.source.setAbsoluteValue(control, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return false;
        }

        const auto notice = actions.takeCaptureNotice();
        if(!context.expectTrue("capture completes after the control is released", notice == Action::Types::Binding::CaptureState::Captured))
        {
            return false;
        }

        const auto applied = actions.takeAppliedBinding();
        return context.expectTrue(
            "capture reports its applied profile edit",
            applied.has_value() && applied->id.isValid() && applied->mode == mode &&
                applied->removedBindingCount == (mode == Runtime::BindingEditMode::Replace ? initialBindingCount : 0U));
    }

    void testFixedExitAndRebindableButtonAction(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()))
        {
            return;
        }

        if(!context.expectTrue("Escape is the default Exit binding", bindingCount(actions, "app.exit") == 1))
        {
            return;
        }
        if(!context.expectTrue("Escape baseline publishes", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        if(!context.expectTrue("default Escape press publishes", input.source.setAbsoluteValue(input.escape, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("default Escape requests exit", actions.exitRequested()));

        if(!context.expectTrue("default Escape release publishes", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        // Verify edits affect the unbound test action while the Exit shortcut stays fixed.
        if(!context.expectTrue("runtime action map resets", actions.initialize().ok()))
        {
            return;
        }

        if(!captureControl(context, input, actions, input.enter, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Replace))
        {
            return;
        }
        static_cast<void>(context.expectTrue("captured Enter is installed on the button test", bindingCount(actions, "test.button") == 1));
        static_cast<void>(context.expectEq("Exit remains bound to Escape", 1U, bindingCount(actions, "app.exit")));
        static_cast<void>(context.expectTrue(
            "semantic Enter capture is device-independent",
            actions.takeCaptureBindingStatus() == Action::Types::Binding::Status::Ready));

        if(!context.expectTrue("weak-identity Enter press publishes", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectFalse("captured Enter does not change Exit", actions.exitRequested()));
        const Action::Types::ActionState *buttonState = actions.buttonTestState();
        static_cast<void>(context.expectTrue("captured Enter activates the button test", buttonState != nullptr && buttonState->active));
    }

    void testRuntimeShortcutActions(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()))
        {
            return;
        }

        // Establish known released states before checking shortcut transitions.
        if(!context.expectTrue("Escape baseline publishes", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !context.expectTrue("F2 baseline publishes", input.source.setAbsoluteValue(input.f2, false).ok()) ||
           !context.expectTrue("Enter baseline publishes", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        if(!context.expectTrue("F2 press publishes", input.source.setAbsoluteValue(input.f2, true).ok()) || !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("F2 requests rebinding once", actions.takeRebindRequest()));
        static_cast<void>(context.expectFalse("rebind request is consumed", actions.takeRebindRequest()));

        if(!context.expectTrue("F2 release publishes", input.source.setAbsoluteValue(input.f2, false).ok()) || !input.synchronize(context, actions))
        {
            return;
        }

        if(!context.expectTrue("prompt F2 press publishes", input.source.setAbsoluteValue(input.f2, true).ok()) ||
           !input.synchronize(context, actions))
        {
            return;
        }
        static_cast<void>(context.expectFalse("prompt input does not request another rebind", actions.takeRebindRequest()));

        if(!context.expectTrue("prompt F2 release publishes", input.source.setAbsoluteValue(input.f2, false).ok()) ||
           !input.synchronize(context, actions))
        {
            return;
        }

        if(!context.expectTrue("F2 can request rebinding again", input.source.setAbsoluteValue(input.f2, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("second F2 press requests rebinding", actions.takeRebindRequest()));
        static_cast<void>(context.expectFalse("second rebind request is consumed", actions.takeRebindRequest()));

        if(!context.expectTrue("F2 second release publishes", input.source.setAbsoluteValue(input.f2, false).ok()) ||
           !input.synchronize(context, actions))
        {
            return;
        }

        if(!context.expectTrue("Enter press publishes", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Enter requests a binding report", actions.takeBindingReportRequest()));
        static_cast<void>(context.expectFalse("binding report request is consumed", actions.takeBindingReportRequest()));

        if(!context.expectTrue("Enter release publishes", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !input.synchronize(context, actions))
        {
            return;
        }

        if(!context.expectTrue(
               "capture starts for the unbound test action",
               actions.beginCapture(input.frame, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Add).ok()))
        {
            return;
        }
        if(!context.expectTrue("F2 capture press publishes", input.source.setAbsoluteValue(input.f2, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectFalse("captured F2 does not reopen the prompt", actions.takeRebindRequest()));

        if(!context.expectTrue("F2 capture release publishes", input.source.setAbsoluteValue(input.f2, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "captured F2 binding is applied to the unbound action",
            actions.takeCaptureNotice() == Action::Types::Binding::CaptureState::Captured && bindingCount(actions, "test.button") == 1));

        if(!context.expectTrue(
               "capture can start again after a completed capture",
               actions.beginCapture(input.frame, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Add).ok()) ||
           !context.expectTrue("Escape cancel press publishes", input.source.setAbsoluteValue(input.escape, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "Escape cancels capture without adding a binding",
            actions.takeCaptureNotice() == Action::Types::Binding::CaptureState::Cancelled && bindingCount(actions, "test.button") == 1));
        static_cast<void>(context.expectFalse("Escape does not exit while cancelling capture", actions.exitRequested()));

        if(!context.expectTrue("Escape cancel release publishes", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !updateFrame(context, input, actions) ||
           !context.expectTrue("Escape is restored as the normal Exit binding", input.source.setAbsoluteValue(input.escape, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Escape triggers Exit after capture ends", actions.exitRequested()));
    }

    void testUnboundActionSupportsAddAndReplace(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()))
        {
            return;
        }

        if(!context.expectTrue("button test starts unbound", bindingCount(actions, "test.button") == 0) ||
           !context.expectTrue("scalar test starts unbound", bindingCount(actions, "test.scalar") == 0) ||
           !context.expectTrue("Vector2 test starts unbound", bindingCount(actions, "test.vector2") == 0) ||
           !context.expectTrue("initial button state publishes", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        if(!captureControl(context, input, actions, input.enter, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Add))
        {
            return;
        }
        static_cast<void>(context.expectTrue("first captured binding is added", bindingCount(actions, "test.button") == 1));

        if(!captureControl(context, input, actions, input.f2, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Add))
        {
            return;
        }
        const auto addedBindings = actions.bindings();
        const Action::Types::Binding::Definition *firstTestBinding = nullptr;
        const Action::Types::Binding::Definition *secondTestBinding = nullptr;
        for(const Action::Types::Binding::Info &binding : addedBindings)
        {
            if(binding.definition.actionKey != "test.button")
            {
                continue;
            }
            if(firstTestBinding == nullptr)
            {
                firstTestBinding = &binding.definition;
            }
            else
            {
                secondTestBinding = &binding.definition;
            }
        }
        static_cast<void>(context.expectTrue(
            "Add keeps both distinct controls as alternatives",
            bindingCount(actions, "test.button") == 2 && firstTestBinding != nullptr && secondTestBinding != nullptr &&
                firstTestBinding->source != secondTestBinding->source));

        if(!captureControl(context, input, actions, input.enter, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Replace))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Replace leaves one binding", bindingCount(actions, "test.button") == 1));
        static_cast<void>(context.expectTrue(
            "semantic Enter capture is device-independent",
            actions.takeCaptureBindingStatus() == Action::Types::Binding::Status::Ready));

        if(!context.expectTrue("weak-identity test control presses", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        const Action::Types::ActionState *testState = actions.buttonTestState();
        static_cast<void>(context.expectTrue("captured Enter activates the button test", testState != nullptr && testState->active));
        static_cast<void>(context.expectTrue("normal Enter shortcut resumes after capture", actions.takeBindingReportRequest()));
        static_cast<void>(context.expectFalse("resumed binding report request is consumed", actions.takeBindingReportRequest()));
    }

    void testCapturedControlCanBeInspectedThenBound(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("capture baseline is released", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        if(!context.expectTrue("capture-only session starts", actions.beginControlCapture(input.frame).ok()) ||
           !context.expectTrue("captured key presses", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions) ||
           !context.expectTrue("captured key releases", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        const Action::Types::Binding::Captured *captured = actions.capturedControl();
        const auto *chord = captured == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&captured->source);
        if(!context.expectTrue(
               "capture returns the key without editing the profile",
               actions.takeCaptureNotice() == Action::Types::Binding::CaptureState::Captured && chord != nullptr && chord->controls.size() == 1 &&
                   bindingCount(actions, "test.button") == 0))
        {
            return;
        }

        actions.discardCapturedControl();
        if(!context.expectTrue(
               "discard leaves the profile unchanged",
               actions.capturedControl() == nullptr && bindingCount(actions, "test.button") == 0) ||
           !context.expectTrue("second capture-only session starts", actions.beginControlCapture(input.frame).ok()) ||
           !context.expectTrue("second captured key presses", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions) ||
           !context.expectTrue("second captured key releases", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        Runtime::BindingCaptureSettings settings{
            .source = Runtime::BindingSourceMode::Chord,
            .gesture = Action::Types::Binding::Press{},
        };
        const auto bindStatus = actions.bindCapturedControl(Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Replace, settings);
        static_cast<void>(context.expectTrue(
            "captured key can be bound later with explicit settings",
            bindStatus.ok() && actions.capturedControl() == nullptr && bindingCount(actions, "test.button") == 1));
    }

    void testUnboundActionCapturesAxis(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()))
        {
            return;
        }

        if(!context.expectTrue("axis neutral baseline publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        if(!context.expectTrue(
               "axis capture starts for the unbound test action",
               actions
                   .beginCapture(
                       input.frame,
                       Runtime::RebindTarget::Vector2Test,
                       Runtime::BindingEditMode::Add,
                       Runtime::BindingCaptureSettings{
                           .source = Runtime::BindingSourceMode::ContinuousValue,
                           .target = Action::Types::ActionComponent::X,
                           .reporting = Input::Types::ReportingMode::Absolute,
                       })
                   .ok()))
        {
            return;
        }

        if(!context.expectTrue("axis movement publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.8F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        if(!context.expectTrue("axis return to neutral publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        std::optional<Action::Types::Binding::CaptureState> notice{};
        for(std::size_t tick = 0; tick < 14 && !notice.has_value(); ++tick)
        {
            if(!updateFrame(context, input, actions))
            {
                return;
            }
            notice = actions.takeCaptureNotice();
        }

        if(!context.expectTrue("axis capture completes after settling", notice == Action::Types::Binding::CaptureState::Captured))
        {
            return;
        }
        if(!updateFrame(context, input, actions))
        {
            return;
        }

        const auto binding = std::find_if(
            actions.bindings().begin(),
            actions.bindings().end(),
            [](const Action::Types::Binding::Info &candidate)
            {
                return candidate.definition.actionKey == "test.vector2";
            });
        const auto *value = binding == actions.bindings().end() ? nullptr : std::get_if<Action::Types::Binding::Value>(&binding->definition.source);
        if(!context.expectTrue("captured axis becomes a numeric value binding", value != nullptr && value->sourceComponent == 0))
        {
            return;
        }

        if(!context.expectTrue(
               "captured axis resolves to its synthetic device",
               actions.bindingStatus(binding->id) == Action::Types::Binding::Status::Ready))
        {
            return;
        }

        if(!context.expectTrue("bound axis value publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.75F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        const Action::Types::ActionState *state = actions.vector2TestState();
        const auto *actionValue = state == nullptr ? nullptr : std::get_if<Action::Types::Vector2>(&state->value);
        if(!context.expectTrue("bound axis updates the Vector2 X component", actionValue != nullptr && std::abs(actionValue->x - 0.75F) < 0.001F))
        {
            return;
        }

        if(!context.expectTrue("bound axis returns to neutral", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        state = actions.vector2TestState();
        actionValue = state == nullptr ? nullptr : std::get_if<Action::Types::Vector2>(&state->value);
        static_cast<void>(context.expectTrue(
            "bound axis clears the Vector2 X component",
            actionValue != nullptr && std::abs(actionValue->x) < 0.001F && std::abs(actionValue->y) < 0.001F));
    }

    void testScalarCapturesNonCenteringAbsoluteAxis(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("scalar axis baseline publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        Runtime::BindingCaptureSettings settings{
            .source = Runtime::BindingSourceMode::ContinuousValue,
            .reporting = Input::Types::ReportingMode::Absolute,
        };
        if(!context.expectTrue(
               "Scalar axis capture starts",
               actions.beginCapture(input.frame, Runtime::RebindTarget::ScalarTest, Runtime::BindingEditMode::Replace, settings).ok()) ||
           !context.expectTrue(
               "Scalar axis moves to a non-neutral position",
               input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.8F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        std::optional<Action::Types::Binding::CaptureState> notice{};
        for(std::size_t tick = 0; tick < 12; ++tick)
        {
            if(!updateFrame(context, input, actions))
            {
                return;
            }
            notice = actions.takeCaptureNotice();
        }
        if(!context.expectTrue(
               "Scalar capture waits for 0.2 seconds without neutral return",
               !notice.has_value() && bindingCount(actions, "test.scalar") == 0))
        {
            return;
        }

        if(!updateFrame(context, input, actions))
        {
            return;
        }
        notice = actions.takeCaptureNotice();
        if(!context.expectTrue("Scalar capture completes after the quiet interval", notice == Action::Types::Binding::CaptureState::Captured))
        {
            return;
        }
        if(!updateFrame(context, input, actions))
        {
            return;
        }

        const auto binding = std::find_if(
            actions.bindings().begin(),
            actions.bindings().end(),
            [](const Action::Types::Binding::Info &candidate)
            {
                return candidate.definition.actionKey == "test.scalar";
            });
        const auto *value = binding == actions.bindings().end() ? nullptr : std::get_if<Action::Types::Binding::Value>(&binding->definition.source);
        if(!context.expectTrue(
               "captured axis becomes a Scalar value binding",
               value != nullptr && value->target == Action::Types::ActionComponent::Scalar && value->sourceComponent == 0))
        {
            return;
        }

        if(!context.expectTrue("Scalar binding resolves", actions.bindingStatus(binding->id) == Action::Types::Binding::Status::Ready) ||
           !context.expectTrue("bound Scalar axis updates", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.65F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        const Action::Types::ActionState *state = actions.scalarTestState();
        const float *scalar = state == nullptr ? nullptr : std::get_if<float>(&state->value);
        static_cast<void>(
            context.expectTrue("Scalar action reports its absolute axis value", scalar != nullptr && std::abs(*scalar - 0.65F) < 0.001F));
    }

    void testButtonBindingContributesToVector2(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("button release baseline publishes", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        Runtime::BindingCaptureSettings settings{
            .source = Runtime::BindingSourceMode::Chord,
            .target = Action::Types::ActionComponent::Y,
            .scale = -1.0F,
        };
        if(!context.expectTrue(
               "button-to-vector binding capture starts",
               actions.beginCapture(input.frame, Runtime::RebindTarget::Vector2Test, Runtime::BindingEditMode::Add, settings).ok()) ||
           !context.expectTrue("captured button presses", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions) ||
           !context.expectTrue("captured button releases", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        if(!context.expectTrue(
               "button-to-vector binding is installed",
               actions.takeCaptureNotice() == Action::Types::Binding::CaptureState::Captured && bindingCount(actions, "test.vector2") == 1))
        {
            return;
        }

        if(!context.expectTrue("mapped button presses", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        const Action::Types::ActionState *state = actions.vector2TestState();
        const auto *value = state == nullptr ? nullptr : std::get_if<Action::Types::Vector2>(&state->value);
        if(!context.expectTrue(
               "button contributes its signed value to the selected vector component",
               value != nullptr && std::abs(value->x) < 0.001F && std::abs(value->y + 1.0F) < 0.001F))
        {
            return;
        }

        if(!context.expectTrue("mapped button releases", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        state = actions.vector2TestState();
        value = state == nullptr ? nullptr : std::get_if<Action::Types::Vector2>(&state->value);
        static_cast<void>(context.expectTrue(
            "button release clears its vector contribution",
            value != nullptr && std::abs(value->x) < 0.001F && std::abs(value->y) < 0.001F));
    }

    void testVector2AcceptsTwoAxisBindings(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("first-axis baseline publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !context.expectTrue("second-axis baseline publishes", input.source.setAbsoluteValue(input.axisY, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        const auto captureAxis = [&](Input::Types::ElementId axis, Action::Types::ActionComponent component, float movement)
        {
            Runtime::BindingCaptureSettings settings{
                .source = Runtime::BindingSourceMode::ContinuousValue,
                .target = component,
                .reporting = Input::Types::ReportingMode::Absolute,
            };
            if(!context.expectTrue(
                   "continuous axis capture starts",
                   actions.beginCapture(input.frame, Runtime::RebindTarget::Vector2Test, Runtime::BindingEditMode::Add, settings).ok()) ||
               !context.expectTrue("axis moves to the capture position", input.source.setAbsoluteValue(axis, Input::Types::Value{movement}).ok()) ||
               !updateFrame(context, input, actions) ||
               !context.expectTrue("axis returns to its neutral position", input.source.setAbsoluteValue(axis, Input::Types::Value{0.0F}).ok()) ||
               !updateFrame(context, input, actions))
            {
                return false;
            }

            std::optional<Action::Types::Binding::CaptureState> notice{};
            for(std::size_t tick = 0; tick < 14 && !notice.has_value(); ++tick)
            {
                if(!updateFrame(context, input, actions))
                {
                    return false;
                }
                notice = actions.takeCaptureNotice();
            }
            return context.expectTrue("axis binding capture completes", notice == Action::Types::Binding::CaptureState::Captured);
        };

        if(!captureAxis(input.axis, Action::Types::ActionComponent::X, 0.75F) ||
           !captureAxis(input.axisY, Action::Types::ActionComponent::Y, -0.5F) ||
           !context.expectTrue("each vector component has its own binding", bindingCount(actions, "test.vector2") == 2))
        {
            return;
        }

        if(!context.expectTrue("first axis moves", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.75F}).ok()) ||
           !context.expectTrue("second axis moves in the same frame", input.source.setAbsoluteValue(input.axisY, Input::Types::Value{-0.5F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        const Action::Types::ActionState *state = actions.vector2TestState();
        const auto *value = state == nullptr ? nullptr : std::get_if<Action::Types::Vector2>(&state->value);
        if(!context.expectTrue("independent axes produce a Vector2 action value", value != nullptr))
        {
            return;
        }
        static_cast<void>(context.expectNear("first axis updates Vector2 X", 0.75, static_cast<double>(value->x), 0.001));
        static_cast<void>(context.expectNear("second axis updates Vector2 Y", -0.5, static_cast<double>(value->y), 0.001));
    }

    void testRuntimeCaptureResumesAfterInputDiscontinuity(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("capture baseline publishes", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        Runtime::BindingCaptureSettings settings{.source = Runtime::BindingSourceMode::Chord};
        if(!context.expectTrue(
               "capture starts before an incomplete frame",
               actions.beginCapture(input.frame, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Add, settings).ok()) ||
           !context.expectTrue("first candidate button presses", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        if(!context.expectTrue("Input marks its next frame incomplete", input.source.markDiscontinuity().ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "capture reports that it paused for Input recovery",
            actions.takeCaptureRecoveryNotice() == Runtime::CaptureRecoveryNotice::Paused));
        static_cast<void>(context.expectFalse("capture remains open during recovery", actions.takeCaptureNotice().has_value()));

        if(!context.expectTrue("a fresh button presses after recovery", input.source.setAbsoluteValue(input.f2, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "capture reports that Input recovered",
            actions.takeCaptureRecoveryNotice() == Runtime::CaptureRecoveryNotice::Resumed));
        if(!context.expectTrue("fresh candidate button releases", input.source.setAbsoluteValue(input.f2, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "capture completes from fresh input after the discontinuity",
            actions.takeCaptureNotice() == Action::Types::Binding::CaptureState::Captured && bindingCount(actions, "test.button") == 1));
    }

    void testCaptureSettingsConfigureTrigger(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("capture baseline publishes", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        Runtime::BindingCaptureSettings settings{
            .source = Runtime::BindingSourceMode::Chord,
            .gesture = Action::Types::Binding::Release{},
        };
        if(!context.expectTrue(
               "capture starts with a selected release trigger",
               actions.beginCapture(input.frame, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Add, settings).ok()))
        {
            return;
        }

        if(!context.expectTrue("configured trigger press publishes", input.source.setAbsoluteValue(input.enter, true).ok()) ||
           !updateFrame(context, input, actions) ||
           !context.expectTrue("configured trigger release publishes", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        const auto binding = std::find_if(
            actions.bindings().begin(),
            actions.bindings().end(),
            [](const Action::Types::Binding::Info &candidate)
            {
                return candidate.definition.actionKey == "test.button";
            });
        const auto *chord = binding == actions.bindings().end() ? nullptr : std::get_if<Action::Types::Binding::Chord>(&binding->definition.source);
        const auto *release = chord == nullptr ? nullptr : std::get_if<Action::Types::Binding::Release>(&chord->gesture);
        static_cast<void>(context.expectTrue(
            "captured binding retains its selected trigger",
            actions.takeCaptureNotice() == Action::Types::Binding::CaptureState::Captured && release != nullptr));
    }

    void testThresholdCaptureUsesAbsoluteReporting(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("axis neutral baseline publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        Runtime::BindingCaptureSettings settings{
            .source = Runtime::BindingSourceMode::AxisThreshold,
        };
        if(!context.expectTrue(
               "numeric-threshold capture starts",
               actions.beginCapture(input.frame, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Add, settings).ok()))
        {
            return;
        }

        if(!context.expectTrue("relative numeric movement publishes", input.source.addRelativeDelta(input.relativeAxis, 0.75F).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectFalse("numeric-threshold capture ignores relative controls", actions.takeCaptureProgressNotice()));

        if(!context.expectTrue("absolute numeric movement publishes", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.8F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("absolute numeric movement starts capture", actions.takeCaptureProgressNotice()));

        if(!context.expectTrue(
               "absolute numeric control returns to neutral",
               input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        std::optional<Action::Types::Binding::CaptureState> notice{};
        for(std::size_t tick = 0; tick < 14 && !notice.has_value(); ++tick)
        {
            if(!updateFrame(context, input, actions))
            {
                return;
            }
            notice = actions.takeCaptureNotice();
        }
        if(!context.expectTrue("numeric-threshold capture completes after settling", notice == Action::Types::Binding::CaptureState::Captured))
        {
            return;
        }

        const auto binding = std::find_if(
            actions.bindings().begin(),
            actions.bindings().end(),
            [](const Action::Types::Binding::Info &candidate)
            {
                return candidate.definition.actionKey == "test.button";
            });
        const auto *threshold =
            binding == actions.bindings().end() ? nullptr : std::get_if<Action::Types::Binding::Threshold>(&binding->definition.source);
        static_cast<void>(context.expectTrue("captured numeric trigger becomes a threshold binding", threshold != nullptr));

        if(!context.expectTrue("axis crosses the button threshold", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.8F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        const Action::Types::ActionState *buttonState = actions.buttonTestState();
        if(!context.expectTrue("numeric threshold activates the Button action", buttonState != nullptr && buttonState->active))
        {
            return;
        }
        if(!context.expectTrue("axis leaves the threshold", input.source.setAbsoluteValue(input.axis, Input::Types::Value{0.0F}).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        buttonState = actions.buttonTestState();
        static_cast<void>(context.expectTrue("numeric threshold deactivates the Button action", buttonState != nullptr && !buttonState->active));
    }

    void testRuntimeCaptureUsesThirtySecondTimeout(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("capture baseline publishes", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }

        if(!context.expectTrue(
               "runtime capture starts",
               actions.beginCapture(input.frame, Runtime::RebindTarget::ButtonTest, Runtime::BindingEditMode::Replace).ok()))
        {
            return;
        }
        if(!updateFrame(context, input, actions, Action::Types::Seconds{5.1F}))
        {
            return;
        }
        static_cast<void>(context.expectTrue("capture remains active after five seconds", !actions.takeCaptureNotice().has_value()));

        if(!updateFrame(context, input, actions, Action::Types::Seconds{25.0F}))
        {
            return;
        }
        static_cast<void>(
            context.expectTrue("capture times out at thirty seconds", actions.takeCaptureNotice() == Action::Types::Binding::CaptureState::TimedOut));

        if(!context.expectTrue("Escape press publishes after timeout", input.source.setAbsoluteValue(input.escape, true).ok()) ||
           !updateFrame(context, input, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("normal Exit context resumes after timeout", actions.exitRequested()));
    }

    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Validation::Tests::RunOptions options = invocation.options;
        options.appendReport = invocation.appendReport;

        TestSupport::Runner runner(RunnerHelpers::makeReportingOptions(options));
        runner.runSuite("Runtime fixed Exit and button test", testFixedExitAndRebindableButtonAction);
        runner.runSuite("Runtime action shortcuts", testRuntimeShortcutActions);
        runner.runSuite("Runtime profile editing", testUnboundActionSupportsAddAndReplace);
        runner.runSuite("Runtime inspect then bind capture", testCapturedControlCanBeInspectedThenBound);
        runner.runSuite("Runtime axis-to-Vector2 binding", testUnboundActionCapturesAxis);
        runner.runSuite("Runtime axis-to-Scalar binding", testScalarCapturesNonCenteringAbsoluteAxis);
        runner.runSuite("Runtime button-to-Vector2 binding", testButtonBindingContributesToVector2);
        runner.runSuite("Runtime two-axis Vector2 binding", testVector2AcceptsTwoAxisBindings);
        runner.runSuite("Runtime capture recovery", testRuntimeCaptureResumesAfterInputDiscontinuity);
        runner.runSuite("Runtime capture trigger settings", testCaptureSettingsConfigureTrigger);
        runner.runSuite("Runtime numeric threshold capture", testThresholdCaptureUsesAbsoluteReporting);
        runner.runSuite("Runtime capture timeout", testRuntimeCaptureUsesThirtySecondTimeout);
        return RunnerHelpers::finalizeRunner(runner);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({.name = "runtime", .order = 27, .run = run});
} // namespace
