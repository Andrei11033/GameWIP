/// @file game.cpp
/// @brief Runtime sequencing for the executable-owned game session.

#include "runtime/game.h"

#include "runtime/actions/action_reports.h"
#include "runtime/actions/runtime_actions.h"
#include "runtime/diagnostics/display_report.h"
#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/extensions/input_extensions.h"
#include "runtime/lifecycle/logger_lifecycle.h"
#include "runtime/logging.h"
#include "runtime/options/runtime_options.h"
#include "runtime/profiling.h"
#include "runtime/runtime_input.h"
#include "runtime/settings/window.h"
#include "runtime/window/window_loop.h"
#include "window_manager/window_manager.h"

#ifndef GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS
#define GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS 0
#endif

#if GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS
#include "window_manager/internal/test_hooks.h"
#endif

#include "logger/logging.h"
#include "logger/message_format.h"
#include "logger/reports.h"

#include <gamewip/version.h>

#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace
{
    namespace Color = GameWIP::Game::Runtime::Profiling::Color;
    namespace Logger = GameWIP::Logger;
    namespace GameLogging = GameWIP::Game::Logging;
    namespace Runtime = GameWIP::Game::Runtime;
    namespace Settings = GameWIP::Game::Runtime::Settings;
    namespace Diagnostics = GameWIP::Game::RuntimeDiagnostics;
    namespace RuntimeInternal = GameWIP::Game::Runtime::Internal;
    using LogArea = GameLogging::Area;

#if GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS
    enum class StartupTestFault
    {
        None,
        MainWindowOpen,
        MainActionProcessor
    };

    /// @brief Reads the source-tree-only Runtime failure selected by an integration test.
    [[nodiscard]] StartupTestFault startupTestFault() noexcept
    {
        const char *value = std::getenv("GAMEWIP_TEST_RUNTIME_STARTUP_FAULT");
        if(value == nullptr)
        {
            return StartupTestFault::None;
        }

        const std::string_view fault{value};
        if(fault == "main_window_open")
        {
            return StartupTestFault::MainWindowOpen;
        }
        if(fault == "main_action_processor")
        {
            return StartupTestFault::MainActionProcessor;
        }
        return StartupTestFault::None;
    }
#endif

    /// ------------------------------------------------------------
    /// Window lifecycle
    /// ------------------------------------------------------------
    [[nodiscard]] GameWIP::Status::Types::Result<void> setupRuntimeInput(GameWIP::Input::System &input, void *)
    {
        GameWIP::Game::Runtime::registerInputExtensions(input);
        return GameWIP::Status::Types::Result<void>::success();
    }

    /// @brief Logs a completed runtime session with its duration and stop reason.
    void logRuntimeStopped(std::string_view stopReason, double elapsedSeconds)
    {
        Logger::info(LogArea::Runtime, Logger::record().field("stop_reason", stopReason), "Stopped after {:.1f}s", Logger::number(elapsedSeconds));
        GameWIP::Game::Runtime::Profiling::message(std::format("Runtime stopped after {:.1f}s", elapsedSeconds));
    }

    /// @brief Reports retained Input health while Manager still owns the open session.
    [[nodiscard]] bool reportManagedInputHealth(GameWIP::WindowManager::Manager &manager)
    {
        const auto status = manager.withInput(
            [](const GameWIP::WindowManager::Types::InputContext &input)
            {
                Diagnostics::reportInputSystemHealth(input.system);
            });
        if(status.ok())
        {
            return true;
        }
        if(status.status().code() != GameWIP::Status::Types::Code::NotOpen)
        {
            Diagnostics::reportWarning(LogArea::Input, "Failed to inspect final Input health", status.status());
        }
        return false;
    }

    /// ------------------------------------------------------------
    /// Runtime option reporting
    /// ------------------------------------------------------------

    [[nodiscard]] std::string inputBackendSelection(const Runtime::Options &options)
    {
        if(!options.inputBackendsConfigured)
        {
            return {};
        }

        if(options.inputBackendCount == 0)
        {
            return "none";
        }

        std::string selection;
        for(std::size_t index = 0; index < options.inputBackendCount; ++index)
        {
            if(!selection.empty())
            {
                selection += ',';
            }
            selection.append(Runtime::inputBackendOptionName(options.inputBackends[index]));
        }
        return selection;
    }

    /// @brief Logs the selected runtime settings at the configured detail level.
    void logRuntimeOptions(const Runtime::Options &options)
    {
        const double loopIntervalMilliseconds = std::chrono::duration<double, std::milli>{options.eventLoopInterval}.count();
        const double loopRateHz = 1000.0 / loopIntervalMilliseconds;

        // Trace records selected values; Debug lists only enabled options.
        if(Logger::shouldLog(Logger::Types::Level::Trace, LogArea::Runtime))
        {
            Logger::Record record = Logger::record();
            record.field("event_loop_interval_ms", loopIntervalMilliseconds)
                .field("event_loop_rate_hz", loopRateHz)
                .field("display_selection", options.displayIndex.has_value() ? "requested_index" : "operating_system_default")
                .field("window_mode", Settings::kWindow.modeName);
            if(options.windowEvents)
            {
                record.field("window_events", true);
            }

            if(options.inputDevices)
            {
                record.field("input_devices_trace", true);
            }

            if(options.inputDebug)
            {
                record.field("input_debug", true);
            }

            if(options.sensorDebug)
            {
                record.field("sensor_debug", true);
            }

            if(options.inputBackendsConfigured)
            {
                record.field("input_backends", inputBackendSelection(options));
            }

            if(options.displayIndex.has_value())
            {
                record.field("display_index", *options.displayIndex);
            }
            Logger::trace(LogArea::Runtime, record, "Runtime configuration");
            return;
        }

        if(!Logger::shouldLog(Logger::Types::Level::Debug, LogArea::Runtime))
        {
            return;
        }

        std::string displaySelection = "OS";
        if(options.displayIndex.has_value())
        {
            displaySelection = std::format("index {}", *options.displayIndex);
        }

        // Build the ordinary summary from active diagnostics and explicit selections.
        std::string enabledOptions;
        const auto appendEnabledOption = [&enabledOptions](bool enabled, std::string_view name)
        {
            if(enabled)
            {
                enabledOptions.append("; ");
                enabledOptions.append(name);
                enabledOptions.append(" on");
            }
        };
        appendEnabledOption(options.windowEvents, "window events");
        appendEnabledOption(options.inputDevices, "input device trace");
        appendEnabledOption(options.inputDebug, "input debug");
        appendEnabledOption(options.sensorDebug, "sensor debug");
        if(options.inputBackendsConfigured)
        {
            enabledOptions.append("; input backends ");
            enabledOptions.append(inputBackendSelection(options));
        }

        Logger::debug(
            LogArea::Runtime,
            "Runtime options: event loop {:.1f}Hz; display={}{}",
            Logger::number(loopRateHz),
            Logger::code(displaySelection),
            enabledOptions);
    }

    /// ------------------------------------------------------------
    /// Session execution
    /// ------------------------------------------------------------

    /// @brief Runs the session through WindowManager-owned Desktop, Input, and Action lifetimes.
    [[nodiscard]] int runSession(const Runtime::Options &options)
    {
        // Display inspection must precede window creation so it logs the pre-fullscreen topology.
        const auto monitors = GameWIP::Game::inspectDisplays();
        if(!monitors.ok())
        {
            Diagnostics::reportFailure(LogArea::Display, "Failed to enumerate displays", monitors.status());
            return EXIT_FAILURE;
        }

        std::optional<GameWIP::Desktop::Types::Display::MonitorId> targetMonitor;
        if(options.displayIndex.has_value())
        {
            if(*options.displayIndex < monitors.value().size())
            {
                targetMonitor = monitors.value()[*options.displayIndex].id;
                Logger::info(
                    LogArea::Display,
                    Logger::record()
                        .field("display_index", *options.displayIndex)
                        .field("monitor_id", targetMonitor->value)
                        .field("display_name", monitors.value()[*options.displayIndex].name),
                    "Using requested display");
            }
            else
            {
                Logger::warn(
                    LogArea::Display,
                    Logger::record()
                        .field("requested_display_index", *options.displayIndex)
                        .field("connected_display_count", monitors.value().size())
                        .field("fallback", "operating_system_default"),
                    "Requested display index is unavailable; using the operating-system default");
            }
        }

        // Keep callback state alive until after Manager has closed its Action workers.
        Runtime::RuntimeActions actions;
        const auto actionStatus = actions.initialize();
        if(!actionStatus.ok())
        {
            Diagnostics::reportFailure(LogArea::Runtime, "Failed to initialize runtime actions", actionStatus.status());
            return EXIT_FAILURE;
        }

#if GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS
        const StartupTestFault startupFault = startupTestFault();
#endif

        // Configure the shared Input session before Manager opens it.
        GameWIP::Input::Types::Configuration inputConfiguration;
        inputConfiguration.captureControlStates = true;
        inputConfiguration.captureRawReports = options.inputDebug && Logger::shouldLog(Logger::Types::Level::Trace, LogArea::Input);
        Runtime::RuntimeInput::applyBackendSelection(options, inputConfiguration);
#if GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS
        if(startupFault != StartupTestFault::None)
        {
            inputConfiguration.enabledBackends.emplace();
        }
#endif
        GameWIP::WindowManager::Types::Settings managerSettings{};
        managerSettings.input = std::move(inputConfiguration);
        managerSettings.inputSetup = &setupRuntimeInput;
        GameWIP::WindowManager::Manager manager(std::move(managerSettings));

        GameWIP::WindowManager::Types::ActionSettings mainActions{.map = actions.map()};
        GameWIP::Desktop::Types::Description mainDescription = Settings::windowDescription(targetMonitor);
#if GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS
        if(startupFault == StartupTestFault::MainActionProcessor)
        {
            mainDescription = {};
            mainDescription.title = "GameWIP Runtime Startup Validation";
            mainDescription.windowed.clientSize = {320, 200};
            mainDescription.activation.visible = false;
            mainDescription.activation.focusable = false;
        }
#endif
        GameWIP::Status::Types::Result<GameWIP::WindowManager::Types::OpenResult> openResult = [&]
        {
            GAMEWIP_PROFILE_ZONE("Open borderless fullscreen window", Color::kInitialization);
            // Handle Main close intent so its borrowed ProgressDialog can close before Main is destroyed.
#if GAMEWIP_RUNTIME_INTERNAL_TEST_HOOKS
            if(startupFault == StartupTestFault::MainWindowOpen)
            {
                GameWIP::WindowManager::Internal::TestHooks::failNextWindowOpen();
            }
            else if(startupFault == StartupTestFault::MainActionProcessor)
            {
                GameWIP::WindowManager::Internal::TestHooks::failNextActionProcessor();
                return manager.open(
                    GameWIP::WindowManager::Types::WindowRole::Main,
                    std::move(mainDescription),
                    std::move(mainActions),
                    GameWIP::WindowManager::Types::InputAttachmentPolicy::Attach,
                    GameWIP::WindowManager::Types::ClosePolicy::Manual);
            }
#endif
            return manager.openMain(std::move(mainDescription), std::move(mainActions), GameWIP::WindowManager::Types::ClosePolicy::Manual);
        }();
        if(!openResult.ok())
        {
            Diagnostics::reportFailure(LogArea::Window, std::format("{} failed to open", Settings::kWindow.logName), openResult.status());
            return EXIT_FAILURE;
        }

        const GameWIP::Desktop::Types::WindowId mainWindow = openResult.value().window;
        if(openResult.value().inputFailure.has_value())
        {
            Diagnostics::reportWarning(
                LogArea::Input,
                "Input startup or attachment failed; the window remains available",
                *openResult.value().inputFailure);
        }
        else
        {
            Logger::info(LogArea::Input, "Input started and linked to the Main window");
        }
        const auto backendStatus = manager.withInput(
            [](const GameWIP::WindowManager::Types::InputContext &input)
            {
                Runtime::RuntimeInput::logBackends(input.system);
            });
        if(!backendStatus.ok() && backendStatus.status().code() != GameWIP::Status::Types::Code::NotOpen)
        {
            Diagnostics::reportWarning(LogArea::Input, "Failed to inspect Input backends", backendStatus.status());
        }
        if(openResult.value().actionFailure.has_value())
        {
            Diagnostics::reportFailure(LogArea::Runtime, "Failed to start Main Action processor", *openResult.value().actionFailure);
            RuntimeInternal::closeActionReports(manager, mainWindow);
            const bool inputWasOpen = reportManagedInputHealth(manager);
            static_cast<void>(manager.closeAll());
            if(inputWasOpen)
            {
                Logger::info(LogArea::Input, "Input stopped");
            }
            return EXIT_FAILURE;
        }

        GameWIP::Game::Runtime::Profiling::message(std::format("{} opened", Settings::kWindow.logName));
        const auto windowSnapshotStatus = manager.withWindow(
            mainWindow,
            [](GameWIP::Desktop::Window &window)
            {
                Diagnostics::logWindowSnapshot(window);
            });
        if(!windowSnapshotStatus.ok())
        {
            Diagnostics::reportFailure(LogArea::Window, "Failed to inspect the Main window", windowSnapshotStatus.status());
            RuntimeInternal::closeActionReports(manager, mainWindow);
            const bool inputWasOpen = reportManagedInputHealth(manager);
            static_cast<void>(manager.closeAll());
            if(inputWasOpen)
            {
                Logger::info(LogArea::Input, "Input stopped");
            }
            return EXIT_FAILURE;
        }

        Logger::info(
            LogArea::Runtime,
            "Runtime started; Escape or Alt+F4 exits, Enter logs bindings, F1 rebinds Boolean, F2 rebinds Scalar, F3 toggles live input monitor");
        GameWIP::Game::Runtime::Profiling::message(
            "Runtime started; Escape or Alt+F4 exits, Enter logs bindings, F1 rebinds Boolean, F2 rebinds Scalar, F3 toggles live input monitor");

        // Run the event loop and report its outcome.
        const auto runStart = std::chrono::steady_clock::now();
        Runtime::EventLoopSummary loopSummary;
        if(!Runtime::pumpWindowEvents(
               manager,
               mainWindow,
               actions,
               options.eventLoopInterval,
               options.windowEvents,
               options.inputDevices,
               options.inputDebug,
               options.sensorDebug,
               loopSummary))
        {
            const double eventLoopSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart).count();
            Runtime::logWindowEventLoopSummary(loopSummary, eventLoopSeconds, "event_loop_failure");
            RuntimeInternal::closeActionReports(manager, mainWindow);
            const bool inputWasOpen = reportManagedInputHealth(manager);
            const auto closeStatus = manager.closeAll();
            if(!closeStatus.ok())
            {
                Diagnostics::reportFailure(LogArea::Window, "Failed to close managed windows after event-loop failure", closeStatus.status());
            }
            else if(inputWasOpen)
            {
                Logger::info(LogArea::Input, "Input stopped");
            }
            const double elapsedSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart).count();
            logRuntimeStopped("event_loop_failure", elapsedSeconds);
            return EXIT_FAILURE;
        }

        const std::string_view stopReason = actions.exitRequested() ? "action_request" : "close_request";
        const double eventLoopSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart).count();
        Runtime::logWindowEventLoopSummary(loopSummary, eventLoopSeconds, stopReason);

        // Close Input and windows on their owner thread through Manager.
        RuntimeInternal::closeActionReports(manager, mainWindow);
        const bool inputWasOpen = reportManagedInputHealth(manager);
        const auto closeStatus = manager.closeAll();
        if(!closeStatus.ok())
        {
            Diagnostics::reportFailure(LogArea::Window, "Failed to close managed windows", closeStatus.status());
        }
        else
        {
            if(inputWasOpen)
            {
                Logger::info(LogArea::Input, "Input stopped");
            }
            Logger::info(LogArea::Window, "Window stopped");
            GameWIP::Game::Runtime::Profiling::message("Managed windows closed");
        }

        const double elapsedSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - runStart).count();
        logRuntimeStopped(stopReason, elapsedSeconds);
        return closeStatus.ok() ? EXIT_SUCCESS : EXIT_FAILURE;
    }

} // namespace

namespace GameWIP::Game
{
    /// ------------------------------------------------------------
    /// Runtime entry point
    /// ------------------------------------------------------------

    int run(int argc, char *const *argv)
    {
        GAMEWIP_PROFILE_ZONE("Game runtime", Color::kRuntime);

        const Runtime::Options options = Runtime::readOptions(argc, argv);
        const Logger::Types::Init::Result loggerInit = Runtime::initializeLogger(options);
        if(!loggerInit.ok() || loggerInit.value().outcome != Logger::Types::Init::Outcome::Started)
        {
            Runtime::reportLoggerInitializationFailure(loggerInit);
            return loggerInit.hasValue() && loggerInit.value().outcome == Logger::Types::Init::Outcome::Started ? Runtime::finishRuntime(EXIT_FAILURE)
                                                                                                                : EXIT_FAILURE;
        }

        Runtime::logLoggerStartup(options);
        Runtime::reportInvalidOptions(options);
        Logger::info(LogArea::Runtime, "GameWIP version {}", GameWIP::Version::display);
        logRuntimeOptions(options);

        int exitCode = EXIT_FAILURE;
        try
        {
            exitCode = runSession(options);
        }
        catch(const std::exception &exception)
        {
            static_cast<void>(Logger::reportError(LogArea::Runtime, "Unhandled C++ exception in game runtime: {}", exception.what()));
        }
        catch(...)
        {
            static_cast<void>(Logger::reportError(LogArea::Runtime, "Unhandled non-standard C++ exception in game runtime"));
        }

        return Runtime::finishRuntime(exitCode);
    }
} // namespace GameWIP::Game
