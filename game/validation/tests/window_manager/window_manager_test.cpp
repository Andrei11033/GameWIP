/// @file window_manager_test.cpp
/// @brief Tests the public WindowManager API without runtime integration.

#include "validation/tests/window_manager/window_manager_test.h"

#include "action/action.h"
#include "desktop/window.h"
#include "input/system.h"
#include "status/result.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"
#include "window_manager/internal/test_hooks.h"
#include "window_manager/window_manager.h"

#include <format>
#include <optional>
#include <thread>
#include <utility>

namespace
{
    namespace Action = GameWIP::Action;
    namespace Desktop = GameWIP::Desktop;
    namespace Input = GameWIP::Input;
    namespace TestSupport = GameWIP::TestSupport;
    namespace WindowManager = GameWIP::WindowManager;

    using GameWIP::Status::Types::Code;

    struct InputSetupState
    {
        std::thread::id callerThread{};
        std::size_t calls = 0;
        bool alwaysSawClosedSystem = true;
        bool alwaysRanOnManagerWorker = true;
    };

    [[nodiscard]] GameWIP::Status::Types::Result<void> setupInput(Input::System &input, void *context)
    {
        auto *state = static_cast<InputSetupState *>(context);
        if(state == nullptr)
        {
            return GameWIP::Status::Types::Result<void>::failure(GameWIP::Status::Types::Status(Code::InvalidArgument));
        }
        ++state->calls;
        state->alwaysSawClosedSystem = state->alwaysSawClosedSystem && !input.isOpen();
        state->alwaysRanOnManagerWorker = state->alwaysRanOnManagerWorker && std::this_thread::get_id() != state->callerThread;
        if(state->calls == 1)
        {
            return GameWIP::Status::Types::Result<void>::failure(GameWIP::Status::Types::Status(Code::Unsupported));
        }
        return GameWIP::Status::Types::Result<void>::success();
    }

    [[nodiscard]] Desktop::Types::Description hiddenWindow()
    {
        Desktop::Types::Description description{};
        description.activation.visible = false;
        description.activation.focusable = false;
        description.activation.requestFocus = false;
        return description;
    }

    void testWindowRolesAndClosePolicies(TestSupport::Context &context)
    {
        WindowManager::Manager manager;
        const auto main =
            manager.open(WindowManager::Types::WindowRole::Main, hiddenWindow(), std::nullopt, WindowManager::Types::InputAttachmentPolicy::None);
        const auto auxiliary = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            std::nullopt,
            WindowManager::Types::InputAttachmentPolicy::None);
        const auto secondMain =
            manager.open(WindowManager::Types::WindowRole::Main, hiddenWindow(), std::nullopt, WindowManager::Types::InputAttachmentPolicy::None);
        const bool initialStateIsValid = main.ok() && auxiliary.ok() && secondMain.status().code() == Code::AlreadyExists;
        static_cast<void>(context.expectTrue("one Main and multiple Auxiliary windows can be managed", initialStateIsValid));
        if(!initialStateIsValid)
        {
            return;
        }

        const auto idleUpdate = manager.update(Action::Types::Seconds{0.016F});
        static_cast<void>(context.expectTrue(
            "Action update state stays false when no processors are managed",
            idleUpdate.ok() && !idleUpdate.value().actionProcessorsUpdated));

        const auto auxiliaryClose = manager.close(auxiliary.value().window);
        const auto remainingWindows = manager.windows();
        const bool auxiliaryClosesIndependently = auxiliaryClose.ok() && remainingWindows.ok() && remainingWindows.value().size() == 1 &&
                                                  remainingWindows.value().front().id == main.value().window;
        static_cast<void>(context.expectTrue("closing Auxiliary leaves Main open", auxiliaryClosesIndependently));

        const auto mainClose = manager.close(main.value().window);
        const auto openState = manager.isOpen();
        static_cast<void>(context.expectTrue("closing Main closes every managed window", mainClose.ok() && openState.ok() && !openState.value()));
    }

    void testManualCloseRequests(TestSupport::Context &context)
    {
        WindowManager::Manager manager;
        const auto window = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            std::nullopt,
            WindowManager::Types::InputAttachmentPolicy::None,
            WindowManager::Types::ClosePolicy::Manual);
        if(!context.expectTrue("Manual close window opens", window.ok()))
        {
            return;
        }

        const bool queued = manager.requestClose(window.value().window).ok() && manager.update(Action::Types::Seconds{0.016F}).ok();
        const auto requests = manager.takeCloseRequests();
        const auto windows = manager.windows();
        const bool manualRequestIsReported = queued && requests.ok() && requests.value().size() == 1 &&
                                             requests.value().front().window == window.value().window && windows.ok() && windows.value().size() == 1;
        static_cast<void>(context.expectTrue("Manual reports close intent and keeps the window open", manualRequestIsReported));

        const bool dismissed = manager.dismissCloseRequest(window.value().window).ok() && manager.requestClose(window.value().window).ok() &&
                               manager.update(Action::Types::Seconds{0.016F}).ok();
        const auto repeatedRequests = manager.takeCloseRequests();
        static_cast<void>(context.expectTrue(
            "dismiss allows a later Manual close request",
            dismissed && repeatedRequests.ok() && repeatedRequests.value().size() == 1 &&
                repeatedRequests.value().front().window == window.value().window));
        static_cast<void>(manager.close(window.value().window));
    }

    void testInputSetupCallback(TestSupport::Context &context)
    {
        Action::MapDefinition definition{
            .contexts = {{.key = "setup", .activeByDefault = true}},
            .actions = {{.key = "setup.test", .kind = Action::Types::ActionKind::Button, .contexts = {"setup"}}},
        };
        const auto map = Action::Map::create(std::move(definition));
        if(!context.expectTrue("Action map is created for Input setup test", map.ok()))
        {
            return;
        }

        InputSetupState setupState{.callerThread = std::this_thread::get_id()};
        WindowManager::Types::Settings settings{};
        settings.input.enabledBackends.emplace();
        settings.inputSetup = &setupInput;
        settings.inputSetupContext = &setupState;
        WindowManager::Manager manager(settings);

        const auto first = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            WindowManager::Types::ActionSettings{.map = map.value()},
            WindowManager::Types::InputAttachmentPolicy::None);
        const auto second = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            WindowManager::Types::ActionSettings{.map = map.value()},
            WindowManager::Types::InputAttachmentPolicy::None);
        const bool retriedBeforeOpen = first.ok() && first.value().inputFailure.has_value() && second.ok() &&
                                       !second.value().inputFailure.has_value() && !first.value().actionFailure.has_value() &&
                                       !second.value().actionFailure.has_value() && setupState.calls == 2 &&
                                       setupState.alwaysSawClosedSystem && setupState.alwaysRanOnManagerWorker;
        static_cast<void>(context.expectTrue("Input setup runs before each fresh open and a failed setup can retry", retriedBeforeOpen));
        static_cast<void>(manager.closeAll());
    }

    void testRecoverableInputCaptureFailure(TestSupport::Context &context)
    {
        WindowManager::Internal::TestHooks::resetFailures();

        Action::MapDefinition definition{
            .contexts = {{.key = "gameplay", .activeByDefault = true}},
            .actions = {{.key = "game.test", .kind = Action::Types::ActionKind::Button, .contexts = {"gameplay"}}},
        };
        const auto map = Action::Map::create(std::move(definition));
        if(!context.expectTrue("Action map is created for recoverable capture failure", map.ok()))
        {
            return;
        }

        WindowManager::Types::Settings settings{};
        settings.input.enabledBackends.emplace();
        WindowManager::Manager manager(settings);
        const auto main = manager.open(
            WindowManager::Types::WindowRole::Main,
            hiddenWindow(),
            WindowManager::Types::ActionSettings{.map = map.value()},
            WindowManager::Types::InputAttachmentPolicy::None);
        if(!context.expectTrue("Main Input and Action open", main.ok() && !main.value().actionFailure.has_value()))
        {
            return;
        }

        WindowManager::Internal::TestHooks::failNextInputCapture();
        const auto failedCapture = manager.update(Action::Types::Seconds{0.125F});
        const bool captureFailureIsRecoverable = failedCapture.ok() && failedCapture.value().inputFailure.has_value() &&
                                                 failedCapture.value().inputFailure->code() == Code::ResourceBusy &&
                                                 !failedCapture.value().inputCaptured && !failedCapture.value().actionProcessorsUpdated;
        static_cast<void>(context.expectTrue("Input capture failure is reported and skips Action for this call", captureFailureIsRecoverable));

        const auto recoveredCapture = manager.update(Action::Types::Seconds{0.25F});
        Action::Types::Seconds actionElapsed{};
        const auto processorStatus = manager.withActionProcessor(
            main.value().window,
            [&](Action::Processor &, const WindowManager::Types::ActionContext &actionContext)
            {
                actionElapsed = actionContext.elapsed;
            });
        const bool elapsedWasCarried = recoveredCapture.ok() && recoveredCapture.value().inputCaptured &&
                                       recoveredCapture.value().actionProcessorsUpdated && processorStatus.ok() &&
                                       actionElapsed.count() == 0.375F;
        static_cast<void>(context.expectTrue("elapsed from a failed capture reaches the next Action update", elapsedWasCarried));
        WindowManager::Internal::TestHooks::resetFailures();
        static_cast<void>(manager.closeAll());
    }

    void testInjectedStartupFailures(TestSupport::Context &context)
    {
        WindowManager::Internal::TestHooks::resetFailures();

        Action::MapDefinition definition{
            .contexts = {{.key = "startup", .activeByDefault = true}},
            .actions = {{.key = "startup.test", .kind = Action::Types::ActionKind::Button, .contexts = {"startup"}}},
        };
        const auto map = Action::Map::create(std::move(definition));
        if(!context.expectTrue("Action map is created for startup failure validation", map.ok()))
        {
            return;
        }

        WindowManager::Types::Settings settings{};
        settings.input.enabledBackends.emplace();
        WindowManager::Manager manager(settings);

        WindowManager::Internal::TestHooks::failNextWindowOpen();
        const auto failedWindow = manager.openMain(hiddenWindow());
        static_cast<void>(context.expectTrue(
            "injected Main open failure is returned before native Window creation",
            !failedWindow.ok() && failedWindow.status().code() == Code::ResourceBusy));

        WindowManager::Internal::TestHooks::failNextActionProcessor();
        const auto failedAction = manager.open(
            WindowManager::Types::WindowRole::Main,
            hiddenWindow(),
            WindowManager::Types::ActionSettings{.map = map.value()},
            WindowManager::Types::InputAttachmentPolicy::None);
        const bool actionFailureIsReported = failedAction.ok() && failedAction.value().actionFailure.has_value() &&
                                             failedAction.value().actionFailure->code() == Code::ResourceBusy &&
                                             !failedAction.value().inputFailure.has_value();
        static_cast<void>(
            context.expectTrue("injected Action setup failure remains distinct from Window and Input failure", actionFailureIsReported));
        WindowManager::Internal::TestHooks::resetFailures();
        static_cast<void>(manager.closeAll());
    }

    void testMainCloseRequestClosesGroup(TestSupport::Context &context)
    {
        WindowManager::Manager manager;
        const auto main =
            manager.open(WindowManager::Types::WindowRole::Main, hiddenWindow(), std::nullopt, WindowManager::Types::InputAttachmentPolicy::None);
        const auto auxiliary = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            std::nullopt,
            WindowManager::Types::InputAttachmentPolicy::None);
        const bool opened = main.ok() && auxiliary.ok();
        if(!context.expectTrue("Main and Auxiliary open for grouped close", opened))
        {
            return;
        }

        const auto update = [&]
        {
            const bool requestedMain = manager.requestClose(main.value().window).ok();
            const auto updateResult = manager.update(Action::Types::Seconds{0.016F});
            const auto closeRequests = manager.takeCloseRequests();
            const bool notified = closeRequests.ok() && closeRequests.value().size() == 1 &&
                                  closeRequests.value().front().window == main.value().window;
            return requestedMain && updateResult.ok() && notified;
        }();
        const auto openState = manager.isOpen();
        static_cast<void>(context.expectTrue("Main close request closes the group and remains observable", update && openState.ok() && !openState.value()));
    }

    void testOwnerThreadAndReentrancy(TestSupport::Context &context)
    {
        WindowManager::Manager manager;
        const auto window = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            std::nullopt,
            WindowManager::Types::InputAttachmentPolicy::None);
        if(!context.expectTrue("window opens for owner-thread callback", window.ok()))
        {
            return;
        }

        bool windowHasOwnerThread = false;
        bool callbackRunsAwayFromCaller = false;
        bool recursiveManagerCallIsRejected = false;
        const std::thread::id callerThread = std::this_thread::get_id();
        const auto callbackStatus = manager.withWindow(
            window.value().window,
            [&](Desktop::Window &borrowed)
            {
                windowHasOwnerThread = borrowed.ownedByCurrentThread();
                callbackRunsAwayFromCaller = std::this_thread::get_id() != callerThread;
                const auto recursiveCall = manager.isOpen();
                recursiveManagerCallIsRejected = !recursiveCall.ok() && recursiveCall.status().code() == Code::ResourceBusy;
            });
        static_cast<void>(context.expectTrue(
            "withWindow runs on the owner thread and rejects recursive Manager calls",
            callbackStatus.ok() && windowHasOwnerThread && callbackRunsAwayFromCaller && recursiveManagerCallIsRejected));
        static_cast<void>(manager.closeAll());
    }

    void testActionWorkersAndInputAccess(TestSupport::Context &context)
    {
        Action::MapDefinition definition{
            .contexts = {{.key = "gameplay", .activeByDefault = true}},
            .actions = {{.key = "game.test", .kind = Action::Types::ActionKind::Button, .contexts = {"gameplay"}}},
        };
        const auto mapResult = Action::Map::create(std::move(definition));
        if(!context.expectTrue("Action map is created", mapResult.ok()))
        {
            return;
        }
        const auto action = mapResult.value().findAction("game.test");
        if(!context.expectTrue("Action map exposes its stable action ID", action.has_value()))
        {
            return;
        }

        WindowManager::Types::Settings settings{};
        settings.input.enabledBackends.emplace();
        WindowManager::Manager manager(settings);
        WindowManager::Types::ActionSettings mainAction{.map = mapResult.value()};
        WindowManager::Types::ActionSettings toolAction{.map = mapResult.value(), .worker = WindowManager::Types::ActionWorkerMode::Dedicated};
        const auto main = manager.open(
            WindowManager::Types::WindowRole::Main,
            hiddenWindow(),
            std::move(mainAction),
            WindowManager::Types::InputAttachmentPolicy::None);
        const auto tool = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            std::move(toolAction),
            WindowManager::Types::InputAttachmentPolicy::None);
        const bool processorsOpened = main.ok() && tool.ok() && !main.value().actionFailure.has_value() && !tool.value().actionFailure.has_value();
        if(!context.expectTrue("Main and Tool Action processors start", processorsOpened))
        {
            return;
        }

        const auto updateResult = manager.update(Action::Types::Seconds{0.02F});
        const bool updated = updateResult.ok() && updateResult.value().inputCaptured && updateResult.value().actionProcessorsUpdated;
        bool inputCallbackRanOnOwner = false;
        bool inputCallbackGotFrame = false;
        bool inputCallbackRejectedManagerReentry = false;
        const std::thread::id callerThread = std::this_thread::get_id();
        const auto inputStatus = manager.withInput(
            [&](const WindowManager::Types::InputContext &input)
            {
                inputCallbackRanOnOwner = input.system.ownedByCurrentThread() && std::this_thread::get_id() != callerThread;
                inputCallbackGotFrame = input.frame.events().empty() && input.elapsed.count() == 0.02F;
                const auto recursiveCall = manager.isOpen();
                inputCallbackRejectedManagerReentry = !recursiveCall.ok() && recursiveCall.status().code() == Code::ResourceBusy;
            });

        std::thread::id mainWorkerThread{};
        std::thread::id toolWorkerThread{};
        bool mainUsesGlobalInput = false;
        bool toolExcludesGlobalInput = false;
        const auto mainProcessorStatus = manager.withActionProcessor(
            main.value().window,
            [&](Action::Processor &processor, const WindowManager::Types::ActionContext &actionContext)
            {
                mainWorkerThread = std::this_thread::get_id();
                mainUsesGlobalInput = actionContext.scope.includeDeviceWide && processor.state(*action) != nullptr;
            });
        const auto toolProcessorStatus = manager.withActionProcessor(
            tool.value().window,
            [&](Action::Processor &processor, const WindowManager::Types::ActionContext &actionContext)
            {
                toolWorkerThread = std::this_thread::get_id();
                toolExcludesGlobalInput = !actionContext.scope.includeDeviceWide && processor.state(*action) != nullptr;
            });
        const bool workerContracts = mainProcessorStatus.ok() && toolProcessorStatus.ok() && mainWorkerThread != toolWorkerThread &&
                                     mainWorkerThread != callerThread && toolWorkerThread != callerThread && mainUsesGlobalInput &&
                                     toolExcludesGlobalInput;
        static_cast<void>(context.expectTrue(
            "withInput exposes the latest frame on the Manager worker",
            updated && inputStatus.ok() && inputCallbackRanOnOwner && inputCallbackGotFrame && inputCallbackRejectedManagerReentry));
        static_cast<void>(context.expectTrue("Shared and Dedicated Action processors use independent workers and role scopes", workerContracts));

        bool repeatedManagerCallsCompleted = true;
        for(std::size_t index = 0; index < 512; ++index)
        {
            const auto windowStatus = manager.withWindow(main.value().window, [](Desktop::Window &) {});
            const auto repeatedInputStatus = manager.withInput([](const WindowManager::Types::InputContext &) {});
            if(!windowStatus.ok() || !repeatedInputStatus.ok())
            {
                repeatedManagerCallsCompleted = false;
                break;
            }
        }
        static_cast<void>(context.expectTrue("repeated Window and Input worker round trips complete", repeatedManagerCallsCompleted));

        const bool deviceWideOverride = manager.setDeviceWideInput(tool.value().window, true).ok();
        bool toolOverrideVisible = false;
        const auto overrideStatus = manager.withActionProcessor(
            tool.value().window,
            [&](Action::Processor &, const WindowManager::Types::ActionContext &actionContext)
            {
                toolOverrideVisible = actionContext.scope.includeDeviceWide;
            });
        static_cast<void>(context.expectTrue(
            "Tool device-wide policy can be changed explicitly",
            deviceWideOverride && overrideStatus.ok() && toolOverrideVisible));
        static_cast<void>(manager.closeAll());
    }

#if WINDOW_MANAGER_TEST_HAS_INPUT_DESKTOP
    void testMultipleWindowInputAttachment(TestSupport::Context &context)
    {
        WindowManager::Types::Settings settings{};
        settings.input.enabledBackends.emplace();
        WindowManager::Manager manager(settings);
        const auto tool = manager.open(
            WindowManager::Types::WindowRole::Auxiliary,
            hiddenWindow(),
            std::nullopt,
            WindowManager::Types::InputAttachmentPolicy::Attach);
        const auto main =
            manager.open(WindowManager::Types::WindowRole::Main, hiddenWindow(), std::nullopt, WindowManager::Types::InputAttachmentPolicy::Attach);
        const bool surfacesOpened = tool.ok() && main.ok() && tool.value().inputSurface.has_value() && main.value().inputSurface.has_value() &&
                                    tool.value().inputSurface->isValid() && main.value().inputSurface->isValid() &&
                                    tool.value().inputSurface != main.value().inputSurface;
        if(!context.expectTrue("two windows receive distinct Input surfaces", surfacesOpened))
        {
            return;
        }

        const auto toolClose = manager.close(tool.value().window);
        const auto backends = manager.inputBackends();
        const auto windows = manager.windows();
        const bool remainingMainKeepsInput = toolClose.ok() && backends.ok() && windows.ok() && windows.value().size() == 1 &&
                                             windows.value().front().id == main.value().window && windows.value().front().inputSurface.has_value();
        static_cast<void>(context.expectTrue("detaching the Input anchor rebinds providers to the remaining window", remainingMainKeepsInput));
        static_cast<void>(manager.closeAll());
    }
#endif
} // namespace

namespace GameWIP::Test
{
    int runWindowManagerTests(const WindowManagerTestOptions &options)
    {
        const TestSupport::Types::Reporting::Options reportOptions = GameWIP::Test::Internal::RunnerHelpers::makeReportingOptions(options);
        TestSupport::Runner runner(reportOptions);

        runner.runSuite("Window roles and close policy", testWindowRolesAndClosePolicies);
        runner.runSuite("Manual close requests", testManualCloseRequests);
        runner.runSuite("Input setup callback", testInputSetupCallback);
        runner.runSuite("Recoverable Input capture failure", testRecoverableInputCaptureFailure);
        runner.runSuite("Injected startup failures", testInjectedStartupFailures);
        runner.runSuite("Main close policy", testMainCloseRequestClosesGroup);
        runner.runSuite("Owner-thread callbacks", testOwnerThreadAndReentrancy);
        runner.runSuite("Input and Action workers", testActionWorkersAndInputAccess);
#if WINDOW_MANAGER_TEST_HAS_INPUT_DESKTOP
        runner.runSuite("Multiple-window Input attachment", testMultipleWindowInputAttachment);
#endif

        const TestSupport::Types::Reporting::Summary result = runner.result();
        runner.summary(std::format("WindowManager checks passed={} failed={} skipped={}", result.passed, result.failed, result.skipped));
        return GameWIP::Test::Internal::RunnerHelpers::finalizeRunner(runner);
    }
} // namespace GameWIP::Test
