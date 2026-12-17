/// @file runtime_actions_test.cpp
/// @brief Verifies the runtime's default Escape action through captured Input frames.

#include "runtime/actions/runtime_actions.h"

#include "input/standard.h"
#include "input/synthetic.h"
#include "status/result.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"
#include "validation/tests/registry.h"

namespace
{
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
                    },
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
            return true;
        }

        [[nodiscard]] bool update(Runtime::RuntimeActions &actions)
        {
            if(!system.capture(frame).ok())
            {
                return false;
            }

            const auto devices = system.devices();
            if(!devices.ok())
            {
                return false;
            }

            return actions.update(frame, devices.value(), GameWIP::Action::Types::Seconds{0.016F}).ok();
        }
    };

    void testEscapeRequestsExit(TestSupport::Context &context)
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

        if(!context.expectTrue("Escape baseline publishes", input.source.setAbsoluteValue(input.escape, false).ok()))
        {
            return;
        }
        if(!context.expectTrue("Escape baseline frame updates", input.update(actions)))
        {
            return;
        }
        static_cast<void>(context.expectFalse("Escape baseline does not request exit", actions.exitRequested()));

        if(!context.expectTrue("Escape press publishes", input.source.setAbsoluteValue(input.escape, true).ok()))
        {
            return;
        }
        if(!context.expectTrue("Escape press frame updates", input.update(actions)))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Escape press requests runtime exit", actions.exitRequested()));
    }

    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Validation::Tests::RunOptions options = invocation.options;
        options.appendReport = invocation.appendReport;

        TestSupport::Runner runner(RunnerHelpers::makeReportingOptions(options));
        runner.runSuite("Runtime Escape action", testEscapeRequestsExit);
        return RunnerHelpers::finalizeRunner(runner);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({.name = "runtime", .order = 27, .run = run});
} // namespace
