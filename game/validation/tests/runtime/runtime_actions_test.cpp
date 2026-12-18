/// @file runtime_actions_test.cpp
/// @brief Verifies the runtime's application Action shortcuts.

#include "runtime/actions/runtime_actions.h"

#include "input/standard.h"
#include "input/synthetic.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"
#include "validation/tests/registry.h"

#include <algorithm>
#include <string_view>

namespace
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Runtime = GameWIP::Game::Runtime;
    namespace Status = GameWIP::Status;
    namespace TestSupport = GameWIP::TestSupport;
    namespace RunnerHelpers = GameWIP::Test::Internal::RunnerHelpers;

    struct InputFixture
    {
        // Synthetic Input session
        Input::System system{};
        Input::Synthetic::Source source{};
        Input::Types::Frame frame{};

        // Runtime shortcuts
        Input::Types::ElementId escape{};
        Input::Types::ElementId enter{};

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
            if(!escapeElement.ok() || !enterElement.ok())
            {
                return false;
            }

            escape = escapeElement.value();
            enter = enterElement.value();
            return true;
        }

        [[nodiscard]] bool update(TestSupport::Context &context, Runtime::RuntimeActions &actions)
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

            const auto updateStatus = actions.update(frame, devices.value(), Action::Types::Seconds{0.016F});
            if(!updateStatus.ok())
            {
                static_cast<void>(context.expectEq("Action frame processing succeeds", Status::Types::Code::Success, updateStatus.status().code()));
                return false;
            }
            return true;
        }
    };

    [[nodiscard]] std::size_t bindingCount(const Runtime::RuntimeActions &actions, std::string_view actionKey)
    {
        const auto bindings = actions.bindings();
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

        static_cast<void>(context.expectTrue("Escape is the default Exit binding", bindingCount(actions, "app.exit") == 1));
        static_cast<void>(context.expectTrue("Enter is the default binding report", bindingCount(actions, "app.logBindings") == 1));
        static_cast<void>(context.expectTrue("runtime exposes only application bindings", actions.bindings().size() == 2));

        InputFixture input;
        if(!context.expectTrue("synthetic Input fixture starts", input.start()) ||
           !context.expectTrue("Escape baseline is released", input.source.setAbsoluteValue(input.escape, false).ok()) ||
           !context.expectTrue("Enter baseline is released", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !input.update(context, actions))
        {
            return;
        }

        // Enter reports the active Action profile without ending the session.
        if(!context.expectTrue("Enter press is published", input.source.setAbsoluteValue(input.enter, true).ok()) || !input.update(context, actions))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Enter requests one binding report", actions.takeBindingReportRequest()));
        static_cast<void>(context.expectFalse("binding report request is consumed", actions.takeBindingReportRequest()));
        static_cast<void>(context.expectFalse("Enter does not request exit", actions.exitRequested()));

        if(!context.expectTrue("Enter release is published", input.source.setAbsoluteValue(input.enter, false).ok()) ||
           !input.update(context, actions))
        {
            return;
        }

        // Escape invokes the application exit action.
        if(!context.expectTrue("Escape press is published", input.source.setAbsoluteValue(input.escape, true).ok()) ||
           !input.update(context, actions))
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
        runner.runSuite("Runtime Action shortcuts", testRuntimeActionShortcuts);
        return RunnerHelpers::finalizeRunner(runner);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({.name = "runtime", .order = 27, .run = run});
} // namespace
