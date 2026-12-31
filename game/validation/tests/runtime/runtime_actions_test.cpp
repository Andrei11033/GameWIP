/// @file runtime_actions_test.cpp
/// @brief Verifies the runtime's application Action shortcuts.

#include "runtime/actions/runtime_actions.h"
#include "runtime/diagnostics/input/event_format.h"
#include "runtime/options/runtime_options.h"

#include "input/standard.h"
#include "input/synthetic.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"
#include "validation/tests/registry.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Runtime = GameWIP::Game::Runtime;
    namespace Status = GameWIP::Status;
    namespace TestSupport = GameWIP::TestSupport;
    namespace RunnerHelpers = GameWIP::Test::Internal::RunnerHelpers;

    /// ------------------------------------------------------------
    /// Input diagnostic names
    /// ------------------------------------------------------------

    void testControlNames(TestSupport::Context &context)
    {
        namespace Names = GameWIP::Game::RuntimeDiagnostics::InputEventFormat;
        namespace Standard = Input::Standard;
        using Domain = Input::Types::StandardDomain;
        static_cast<void>(context.expectEq("diagnostics use punctuation", std::string{"-"}, Names::controlName(Standard::Key::Minus)));
        static_cast<void>(context.expectEq("diagnostics use Numpad", std::string{"Numpad 0"}, Names::controlName(Standard::Key::Keypad0)));
        static_cast<void>(context.expectEq("diagnostics omit gamepad prefix", std::string{"South"}, Names::controlName(Standard::Gamepad::South)));
        static_cast<void>(context.expectEq("diagnostics keep extended F keys", std::string{"F13"}, Names::controlName({Domain::Keyboard, 0x68})));
        static_cast<void>(context.expectEq("diagnostics keep non-US key", std::string{"Non-US \\"}, Names::controlName({Domain::Keyboard, 0x64})));
        static_cast<void>(context.expectTrue("unknown diagnostic name is empty", Names::controlName({Domain::Gamepad, 0xFF}).empty()));
    }

    /// ------------------------------------------------------------
    /// Runtime option parsing
    /// ------------------------------------------------------------

    void testRuntimeOptions(TestSupport::Context &context)
    {
        TestSupport::ScopedProcessState processState;
        if(!context.expectTrue("runtime options process state is available", processState.status().ok()))
        {
            return;
        }
        TestSupport::ScopedEnvironmentVariable level(processState, Runtime::OptionNames::kLogLevelEnvironment, "error");
        TestSupport::ScopedEnvironmentVariable wait(processState, Runtime::OptionNames::kEventWaitEnvironment, "7");
        TestSupport::ScopedEnvironmentVariable display(processState, Runtime::OptionNames::kDisplayIndexEnvironment, "3");
        if(!context.expectTrue("runtime option environment is set", level.status().ok() && wait.status().ok() && display.status().ok()))
        {
            return;
        }

        // Check exact names, repeated switches, diagnostics, and command-line precedence.
        char program[] = "game";
        char ignored[] = "--logLevelExtra=trace";
        char levelValue[] = "--logLevel=debug";
        char invalidLevel[] = "--logLevel=unknown";
        char invalidDevices[] = "--inputDevices=no";
        char invalidDebug[] = "--inputDebug=ignored";
        char debug[] = "--inputDebug";
        char invalidSensor[] = "--sensorDebug=";
        char backends[] = "--inputBackends=hid,rawInput";
        char window[] = "--windowEvents";
        std::array<char *, 10>
            arguments{program, ignored, levelValue, invalidLevel, invalidDevices, invalidDebug, debug, invalidSensor, backends, window};
        const Runtime::Options options = Runtime::readOptions(static_cast<int>(arguments.size()), arguments.data());
        static_cast<void>(
            context.expectEq("valid command-line log level overrides environment", Runtime::Logger::Types::Level::Debug, options.minLevel));
        static_cast<void>(context.expectEq("invalid level retains its value", std::string_view{"unknown"}, options.invalidLogLevel));
        static_cast<void>(context.expectEq("invalid level reports its option name", Runtime::OptionNames::kLogLevel, options.invalidLogLevelSetting));
        static_cast<void>(context.expectEq("command-line level source is retained", std::string_view{"command_line"}, options.logLevelSource));
        static_cast<void>(context.expectEq("unexpected flag value is retained", std::string_view{"no"}, options.invalidInputDevices));
        static_cast<void>(context.expectTrue("later valid flag clears its diagnostic", options.inputDebug && options.invalidInputDebug.empty()));
        static_cast<void>(
            context.expectEq("empty flag value retains its diagnostic", std::string_view{"<unexpected value>"}, options.invalidSensorDebug));
        static_cast<void>(context.expectTrue("window flag is enabled", options.windowEvents));
        static_cast<void>(context.expectTrue(
            "backend order is preserved",
            options.inputBackendsConfigured && options.inputBackendCount == 2 &&
                options.inputBackends[0] == Runtime::InputTypes::BackendKind::Win32Hid &&
                options.inputBackends[1] == Runtime::InputTypes::BackendKind::Win32RawInput));
        static_cast<void>(context.expectEq("environment event wait is parsed", std::chrono::milliseconds{7}, options.eventLoopInterval));
        static_cast<void>(context.expectTrue("environment display index is parsed", options.displayIndex == std::optional<std::size_t>{3}));

        char missingLevel[] = "--logLevel";
        std::array<char *, 3> missingArguments{program, ignored, missingLevel};
        const Runtime::Options missing = Runtime::readOptions(static_cast<int>(missingArguments.size()), missingArguments.data());
        static_cast<void>(context.expectEq("prefix-like unknown option is ignored", Runtime::Logger::Types::Level::Error, missing.minLevel));
        static_cast<void>(context.expectEq("missing log level is diagnosed", std::string_view{"<missing>"}, missing.invalidLogLevel));
        static_cast<void>(context.expectEq("missing log level reports its name", Runtime::OptionNames::kLogLevel, missing.invalidLogLevelSetting));
    }

    struct InputFixture
    {
        // Synthetic Input session
        Input::System system{};
        Input::Synthetic::Source source{};
        Input::Types::Frame frame{};

        // Runtime shortcuts
        Input::Types::ElementId escape{};
        Input::Types::ElementId enter{};
        Input::Types::ElementId f1{};
        Input::Types::ElementId f2{};
        Input::Types::ElementId f3{};
        Input::Types::ElementId sensorAxis{};
        Input::Types::ElementId wheel{};
        Input::Types::ElementId space{};

        ~InputFixture()
        {
            static_cast<void>(source.detach());
            static_cast<void>(system.close());
        }

        [[nodiscard]] bool start()
        {
            Input::Types::Configuration configuration{};
            configuration.enabledBackends.emplace();
            configuration.captureControlStates = true;
            if(!system.open(configuration).ok() || !source.attach(system).ok())
            {
                return false;
            }

            const Input::Types::SyntheticDeviceDescription description{
                .name = "Runtime Action Test Keyboard",
                .persistentKey = "runtime-action-test-keyboard",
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
                            .name = "Enter",
                            .persistentKey = "key-enter",
                            .identity = {.standard = Input::Standard::Key::Enter},
                            .categories = Input::Types::ControlCategory::Key,
                            .controlKind = Input::Types::ControlKind::Button,
                            .kind = Input::Types::ValueKind::Boolean,
                        },
                        {
                            .name = "F1",
                            .persistentKey = "key-f1",
                            .identity = {.standard = Input::Standard::Key::F1},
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
                            .name = "F3",
                            .persistentKey = "key-f3",
                            .identity = {.standard = Input::Standard::Key::F3},
                            .categories = Input::Types::ControlCategory::Key,
                            .controlKind = Input::Types::ControlKind::Button,
                            .kind = Input::Types::ValueKind::Boolean,
                        },
                        {
                            .name = "Space",
                            .persistentKey = "key-space",
                            .identity = {.standard = Input::Standard::Key::Space},
                            .categories = Input::Types::ControlCategory::Key,
                            .controlKind = Input::Types::ControlKind::Button,
                            .kind = Input::Types::ValueKind::Boolean,
                        },
                        {
                            .name = "Sensor axis",
                            .persistentKey = "sensor-axis",
                            .identity = {.standard = Input::Standard::Sensor::Acceleration},
                            .categories = Input::Types::ControlCategory::Sensor,
                            .controlKind = Input::Types::ControlKind::Axis,
                            .kind = Input::Types::ValueKind::Float32,
                            .components =
                                {{.index = 0,
                                  .name = "Sensor axis",
                                  .numeric =
                                      {.minimum = Input::Types::Scalar{-1.0F},
                                       .maximum = Input::Types::Scalar{1.0F},
                                       .neutral = Input::Types::Scalar{0.0F}}}},
                        },
                        {
                            .name = "Wheel",
                            .persistentKey = "wheel",
                            .identity = {.standard = Input::Standard::Mouse::Wheel},
                            .categories = Input::Types::ControlCategory::Wheel,
                            .controlKind = Input::Types::ControlKind::Axis,
                            .kind = Input::Types::ValueKind::Vector2F32,
                            .reporting = Input::Types::ReportingMode::Relative,
                            .components =
                                {{.index = 0, .name = "X", .numeric = {.unit = Input::Types::Unit::Count}},
                                 {.index = 1, .name = "Y", .numeric = {.unit = Input::Types::Unit::Count}}},
                        },
                    },
                .identityConfidence = Input::Types::IdentityConfidence::DeviceUnique,
            };

            const auto device = source.addDevice(description);
            if(!device.ok())
            {
                return false;
            }

            const auto escapeElement = source.findElement(device.value(), "key-escape");
            const auto enterElement = source.findElement(device.value(), "key-enter");
            const auto f1Element = source.findElement(device.value(), "key-f1");
            const auto f2Element = source.findElement(device.value(), "key-f2");
            const auto f3Element = source.findElement(device.value(), "key-f3");
            const auto sensorAxisElement = source.findElement(device.value(), "sensor-axis");
            const auto wheelElement = source.findElement(device.value(), "wheel");
            const auto spaceElement = source.findElement(device.value(), "key-space");
            if(!escapeElement.ok() || !enterElement.ok() || !f1Element.ok() || !f2Element.ok() || !f3Element.ok() || !sensorAxisElement.ok() ||
               !wheelElement.ok() || !spaceElement.ok())
            {
                return false;
            }

            escape = escapeElement.value();
            enter = enterElement.value();
            f1 = f1Element.value();
            f2 = f2Element.value();
            f3 = f3Element.value();
            sensorAxis = sensorAxisElement.value();
            wheel = wheelElement.value();
            space = spaceElement.value();
            return true;
        }

        [[nodiscard]] bool update(
            TestSupport::Context &context,
            Action::Processor &processor,
            Action::Types::UpdateScope scope)
        {
            const auto capture = system.capture(frame);
            if(!capture.ok())
            {
                static_cast<void>(context.expectEq("Input frame capture succeeds", Status::Types::Code::Success, capture.status().code()));
                return false;
            }

            const auto devices = system.devices();
            if(!devices.ok())
            {
                static_cast<void>(context.expectEq("Input descriptors are available", Status::Types::Code::Success, devices.status().code()));
                return false;
            }

            const auto updateStatus = processor.update(frame, devices.value(), Action::Types::Seconds{0.016F}, scope);
            if(!updateStatus.ok())
            {
                static_cast<void>(context.expectEq("Action frame processing succeeds", Status::Types::Code::Success, updateStatus.status().code()));
                return false;
            }
            return true;
        }
    };

    [[nodiscard]] std::size_t bindingCount(
        const Runtime::RuntimeActions &actions,
        const Action::Processor &processor,
        std::string_view actionKey)
    {
        const auto bindings = actions.bindings(processor);
        return static_cast<std::size_t>(std::count_if(
            bindings.begin(),
            bindings.end(),
            [actionKey](const Action::Types::Binding::Info &binding)
            {
                return binding.definition.actionKey == actionKey;
            }));
    }

    void testRuntimeActionShortcuts(TestSupport::Context &context)
    {
        Runtime::RuntimeActions actions;
        if(!context.expectTrue("runtime action map initializes", actions.initialize().ok()))
        {
            return;
        }

        auto profile = actions.map().makeDefaultProfile();
        if(!context.expectTrue("runtime action profile initializes", profile.ok()))
        {
            return;
        }
        auto processorResult = Action::Processor::create(actions.map(), std::move(profile).value());
        if(!context.expectTrue("standalone runtime action processor initializes", processorResult.ok()))
        {
            return;
        }
        Action::Processor &processor = processorResult.value();
        const Action::Types::UpdateScope scope{};

        static_cast<void>(context.expectTrue("Escape is the default Exit binding", bindingCount(actions, processor, "app.exit") == 1));
        static_cast<void>(context.expectTrue("Enter is the default binding report", bindingCount(actions, processor, "app.logBindings") == 1));
        static_cast<void>(context.expectTrue("F1 starts Boolean rebinding", bindingCount(actions, processor, "app.rebindBoolean") == 1));
        static_cast<void>(context.expectTrue("F2 starts Scalar rebinding", bindingCount(actions, processor, "app.rebindScalar") == 1));
        static_cast<void>(context.expectTrue("F3 toggles the live input monitor", bindingCount(actions, processor, "app.showScalar") == 1));
        static_cast<void>(context.expectTrue("runtime exposes application and test bindings", actions.bindings(processor).size() == 7));
        static_cast<void>(context.expectTrue("default wheel binding maps one Scalar component", bindingCount(actions, processor, "test.scalar") == 1));
        const auto initialScalarBinding = std::find_if(
            actions.bindings(processor).begin(),
            actions.bindings(processor).end(),
            [](const Action::Types::Binding::Info &binding)
            {
                return binding.definition.actionKey == "test.scalar";
            });
        const auto *initialScalarValue = initialScalarBinding == actions.bindings(processor).end()
                                             ? nullptr
                                             : std::get_if<Action::Types::Binding::Value>(&initialScalarBinding->definition.source);
        static_cast<void>(
            context.expectTrue("default wheel binding selects X only", initialScalarValue != nullptr && initialScalarValue->sourceComponent == 0));

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("Escape baseline is released", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !context.expectTrue("Enter baseline is released", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !context.expectTrue("F1 baseline is released", input.source.setAbsoluteValue(input.f1, false).ok()) ||
           !context.expectTrue("F2 baseline is released", input.source.setAbsoluteValue(input.f2, false).ok()) ||
           !context.expectTrue("F3 baseline is released", input.source.setAbsoluteValue(input.f3, false).ok()) || !input.update(context, processor, scope))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Boolean test starts released", actions.booleanTestValue(processor) == std::optional<bool>{false}));

        // Enter reports the active Action profile without ending the session.
        if(!context.expectTrue("Enter press is published", input.source.setAbsoluteValue(input.enter, true).ok()) || !input.update(context, processor, scope))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Enter requests one binding report", actions.takeBindingReportRequest()));
        static_cast<void>(context.expectFalse("binding report request is consumed", actions.takeBindingReportRequest()));
        static_cast<void>(context.expectFalse("Enter does not request exit", actions.exitRequested()));

        static_cast<void>(input.source.setAbsoluteValue(input.f1, true));
        static_cast<void>(context.expectTrue("F1 press is processed", input.update(context, processor, scope)));
        static_cast<void>(context.expectTrue("F1 requests Boolean rebinding", actions.takeBooleanRebindRequest()));
        static_cast<void>(input.source.setAbsoluteValue(input.f1, false));
        static_cast<void>(context.expectTrue("F1 release is processed", input.update(context, processor, scope)));

        static_cast<void>(context.expectTrue("Boolean capture starts", actions.startBooleanRebind(processor, input.frame, scope).ok()));
        static_cast<void>(input.source.setAbsoluteValue(input.space, true));
        static_cast<void>(context.expectTrue("Boolean capture press is processed", input.update(context, processor, scope)));
        auto booleanDevices = input.system.devices();
        static_cast<void>(context.expectTrue(
            "Boolean capture collects the press",
            booleanDevices.ok() &&
            actions.updateBindingCapture(processor, input.frame, booleanDevices.value(), Action::Types::Seconds{0.016F}, scope).ok()));
        static_cast<void>(input.source.setAbsoluteValue(input.space, false));
        static_cast<void>(context.expectTrue("Boolean capture release is processed", input.update(context, processor, scope)));
        booleanDevices = input.system.devices();
        static_cast<void>(context.expectTrue(
            "Boolean capture applies the replacement binding",
            booleanDevices.ok() &&
            actions.updateBindingCapture(processor, input.frame, booleanDevices.value(), Action::Types::Seconds{0.016F}, scope).ok()));
        static_cast<void>(context.expectFalse("Boolean capture releases its context", actions.bindingCaptureActive()));
        static_cast<void>(context.expectTrue(
            "Boolean binding label reports the captured control",
            actions.scalarMonitorMessage(processor).contains("Boolean bound to: Space")));

        static_cast<void>(input.source.setAbsoluteValue(input.space, true));
        static_cast<void>(context.expectTrue("rebound Boolean press is processed", input.update(context, processor, scope)));
        static_cast<void>(context.expectTrue("Boolean test action becomes active", actions.booleanTestValue(processor) == std::optional<bool>{true}));
        static_cast<void>(context.expectEq(
            "Boolean action reports its Press trigger",
            std::optional{Action::Types::Binding::TriggerKind::Press},
            actions.lastBooleanTrigger()));
        static_cast<void>(context.expectTrue("monitor shows Boolean value", actions.scalarMonitorMessage(processor).contains("Boolean value: true")));
        static_cast<void>(
            context.expectTrue("monitor shows matching action trigger", actions.scalarMonitorMessage(processor).contains("Boolean action triggered: press")));
        static_cast<void>(input.source.setAbsoluteValue(input.space, false));
        static_cast<void>(context.expectTrue("rebound Boolean release is processed", input.update(context, processor, scope)));
        static_cast<void>(context.expectTrue("Boolean test action returns released", actions.booleanTestValue(processor) == std::optional<bool>{false}));

        static_cast<void>(input.source.setAbsoluteValue(input.f2, true));
        static_cast<void>(context.expectTrue("F2 press is processed", input.update(context, processor, scope)));
        static_cast<void>(context.expectTrue("F2 requests Scalar rebinding", actions.takeScalarRebindRequest()));
        static_cast<void>(input.source.setAbsoluteValue(input.f2, false));
        static_cast<void>(context.expectTrue("F2 release is processed", input.update(context, processor, scope)));

        static_cast<void>(input.source.setAbsoluteValue(input.f3, true));
        static_cast<void>(context.expectTrue("F3 press is processed", input.update(context, processor, scope)));
        static_cast<void>(context.expectTrue("F3 requests the live input monitor", actions.takeScalarDisplayRequest()));

        static_cast<void>(context.expectTrue("Scalar capture starts", actions.startScalarRebind(processor, input.frame, scope).ok()));
        static_cast<void>(input.source.setAbsoluteValue(input.sensorAxis, 0.0F));
        static_cast<void>(context.expectTrue("sensor neutral sample is processed", input.update(context, processor, scope)));
        static_cast<void>(input.source.setAbsoluteValue(input.sensorAxis, 0.9F));
        static_cast<void>(context.expectTrue("sensor movement is processed", input.update(context, processor, scope)));
        const auto devices = input.system.devices();
        if(!context.expectTrue("sensor descriptors are available", devices.ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "Scalar capture advances",
            actions.updateBindingCapture(processor, input.frame, devices.value(), Action::Types::Seconds{0.3F}, scope).ok()));
        static_cast<void>(context.expectTrue("Sensor input is excluded from Scalar rebinding", actions.bindingCaptureActive()));
        static_cast<void>(context.expectTrue("next frame is processed", input.update(context, processor, scope)));
        const auto timeoutDevices = input.system.devices();
        static_cast<void>(context.expectTrue(
            "expired Scalar capture advances",
            timeoutDevices.ok() &&
            actions.updateBindingCapture(processor, input.frame, timeoutDevices.value(), Action::Types::Seconds{15.1F}, scope).ok()));
        static_cast<void>(context.expectFalse("timed-out capture releases its context", actions.bindingCaptureActive()));

        static_cast<void>(context.expectTrue("wheel capture starts", actions.startScalarRebind(processor, input.frame, scope).ok()));
        static_cast<void>(input.source.addRelativeDelta(input.wheel, Input::Types::Vector2F32{3.0F, -8.0F}));
        static_cast<void>(context.expectTrue("wheel movement is processed", input.update(context, processor, scope)));
        auto wheelDevices = input.system.devices();
        static_cast<void>(context.expectTrue(
            "wheel capture starts selection window",
            wheelDevices.ok() &&
            actions.updateBindingCapture(processor, input.frame, wheelDevices.value(), Action::Types::Seconds{0.016F}, scope).ok()));
        static_cast<void>(context.expectTrue("wheel selection window advances", input.update(context, processor, scope)));
        wheelDevices = input.system.devices();
        static_cast<void>(context.expectTrue(
            "wheel capture completes",
            wheelDevices.ok() &&
            actions.updateBindingCapture(processor, input.frame, wheelDevices.value(), Action::Types::Seconds{0.3F}, scope).ok()));
        static_cast<void>(context.expectFalse("wheel capture releases its context", actions.bindingCaptureActive()));
        static_cast<void>(context.expectEq(
            "wheel capture replaces one Scalar binding",
            std::size_t{1},
            bindingCount(actions, processor, "test.scalar")));
        const auto reboundScalarBinding = std::find_if(
            actions.bindings(processor).begin(),
            actions.bindings(processor).end(),
            [](const Action::Types::Binding::Info &binding)
            {
                return binding.definition.actionKey == "test.scalar";
            });
        const auto *reboundScalarValue = reboundScalarBinding == actions.bindings(processor).end()
                                             ? nullptr
                                             : std::get_if<Action::Types::Binding::Value>(&reboundScalarBinding->definition.source);
        static_cast<void>(context.expectTrue(
            "wheel capture retains the strongest single component",
            reboundScalarValue != nullptr && reboundScalarValue->sourceComponent == 1));
        static_cast<void>(context.expectTrue("monitor labels selected wheel component", actions.scalarMonitorMessage(processor).contains("Y component")));

        static_cast<void>(input.source.addRelativeDelta(input.wheel, Input::Types::Vector2F32{2.0F, -4.0F}));
        static_cast<void>(context.expectTrue("wheel value update is processed", input.update(context, processor, scope)));
        const auto scalarValue = actions.scalarTestValue(processor);
        static_cast<void>(context.expectTrue("Scalar monitor shows selected wheel component", scalarValue.has_value() && *scalarValue == -4.0F));

        if(!context.expectTrue("Enter release is published", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !input.update(context, processor, scope))
        {
            return;
        }

        // Escape invokes the application exit action.
        if(!context.expectTrue("Escape press is published", input.source.setAbsoluteValue(input.escape, true).ok()) ||
           !input.update(context, processor, scope))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Escape requests runtime exit", actions.exitRequested()));
    }

    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Validation::Tests::RunOptions options = invocation.options;
        options.appendReport = invocation.appendReport;

        TestSupport::Runner runner(RunnerHelpers::makeReportingOptions(options));
        runner.runSuite("Input diagnostic names", testControlNames);
        runner.runSuite("Runtime option parsing", testRuntimeOptions);
        runner.runSuite("Runtime Action shortcuts", testRuntimeActionShortcuts);
        return RunnerHelpers::finalizeRunner(runner);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({.name = "runtime", .order = 27, .run = run});
} // namespace
