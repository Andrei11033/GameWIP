/// @file window_loop.cpp
/// @brief Updates WindowManager and records aggregate runtime telemetry.

#include "window_loop.h"

#include "runtime/actions/action_reports.h"
#include "runtime/actions/runtime_actions.h"
#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"
#include "runtime/profiling.h"

#include "logger/logging.h"
#include "logger/message_format.h"
#include "desktop/window/events.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <thread>

namespace
{
    namespace Color = GameWIP::Game::Runtime::Profiling::Color;
    namespace Logger = GameWIP::Logger;
    namespace Diagnostics = GameWIP::Game::RuntimeDiagnostics;
    namespace RuntimeInternal = GameWIP::Game::Runtime::Internal;
    namespace Input = GameWIP::Input;
    namespace Action = GameWIP::Action;
    using LogArea = GameWIP::Game::Logging::Area;
} // namespace

namespace GameWIP::Game::Runtime
{
    /// ------------------------------------------------------------
    /// Event-loop summary
    /// ------------------------------------------------------------

    void logWindowEventLoopSummary(const EventLoopSummary &summary, double elapsedSeconds, std::string_view outcome)
    {
        if(!Logger::shouldLog(Logger::Types::Level::Debug, LogArea::Window))
        {
            return;
        }

        Logger::Record record = Logger::record();
        record.field("outcome", outcome)
            .field("window_events", summary.eventsDrained)
            .field("input_events", summary.inputEvents)
            .field("device_changes", summary.deviceChanges)
            .field("window_events_dropped", summary.windowEventQueueDrops)
            .field("input_events_dropped", summary.inputEventsDropped)
            .field("input_observations_dropped", summary.inputObservationsDropped);

        const bool logTrace = Logger::shouldLog(Logger::Types::Level::Trace, LogArea::Window);
        if(logTrace)
        {
            record.field("event_pumps", summary.pumps)
                .field("events_dropped_by_pump", summary.eventsDropped)
                .field("input_captures", summary.inputCaptures)
                .field("input_capture_failures", summary.inputCaptureFailures)
                .field("skipped_ticks", summary.skippedTicks)
                .field("total_wait_ms", summary.totalWaitMilliseconds)
                .field("maximum_wait_ms", summary.maximumWaitMilliseconds);
            Logger::trace(LogArea::Window, record, "Runtime event loop summary after {:.1f}s", Logger::number(elapsedSeconds));
        }
        else
        {
            Logger::debug(LogArea::Window, record, "Runtime event summary after {:.1f}s", Logger::number(elapsedSeconds));
        }
    }

    /// ------------------------------------------------------------
    /// Managed Window and Input updates
    /// ------------------------------------------------------------

    bool pumpWindowEvents(
        WindowManager::Manager &manager,
        Desktop::Types::WindowId window,
        RuntimeActions &actions,
        std::chrono::nanoseconds loopInterval,
        bool includeWindowEventDetails,
        bool includeInputTraceDetails,
        bool includeInputControlEvents,
        bool includeInputSensorEvents,
        EventLoopSummary &summary)
    {
        using Clock = std::chrono::steady_clock;
        const Clock::duration cadence = std::chrono::duration_cast<Clock::duration>(loopInterval);
        std::uint64_t reportedDroppedEvents = 0;
        bool inputCaptureFailureReported = false;
        bool inputDevicesLogged = false;
        auto nextUpdateAt = Clock::now() + cadence;
        auto previousUpdateAt = Clock::now();

        while(true)
        {
            // Mark this frame before Manager pumps Desktop and captures Input.
            GameWIP::Game::Runtime::Profiling::frameMark();
            GAMEWIP_PROFILE_ZONE("Runtime event cycle", Color::kFrame);

            const auto updateAt = Clock::now();
            const auto elapsed = std::chrono::duration_cast<Action::Types::Seconds>(updateAt - previousUpdateAt);
            previousUpdateAt = updateAt;
            const auto update = manager.update(elapsed);
            ++summary.pumps;

            if(update.ok())
            {
                summary.eventsDropped += update.value().desktopEventsDropped;
            }

            // Manager retains close intent even when the corresponding window has already closed.
            const auto closeRequests = manager.takeCloseRequests();
            if(!closeRequests.ok())
            {
                Diagnostics::reportFailure(LogArea::Window, "Failed to read Window close requests", closeRequests.status());
                return false;
            }
            bool mainCloseRequested = false;
            for(const WindowManager::Types::CloseRequest &request : closeRequests.value())
            {
                if(request.window == window)
                {
                    mainCloseRequested = true;
                }
            }

            if(!update.ok())
            {
                Diagnostics::reportFailure(LogArea::Window, "WindowManager update failed", update.status());
                return false;
            }

            if(update.value().inputFailure.has_value())
            {
                ++summary.inputCaptureFailures;
                if(!inputCaptureFailureReported)
                {
                    Diagnostics::reportWarning(LogArea::Input, "Input capture failed; the runtime will retry", *update.value().inputFailure);
                    inputCaptureFailureReported = true;
                }
            }
            else if(update.value().inputCaptured && inputCaptureFailureReported)
            {
                Logger::info(LogArea::Input, "Input capture resumed");
                inputCaptureFailureReported = false;
            }

            if(mainCloseRequested)
            {
                break;
            }

            // Drain the Main queue after Manager's one Desktop pump for this cycle.
            const auto windowStatus = manager.withWindow(
                window,
                [&](Desktop::Window &borrowedWindow)
                {
                    std::size_t drained = 0;
                    {
                        GAMEWIP_PROFILE_ZONE("Drain Window Events", Color::kFrame);
                        Desktop::Types::Event event;
                        while(borrowedWindow.popEvent(event))
                        {
                            Diagnostics::logWindowEvent(event, includeWindowEventDetails);
                            ++drained;
                        }
                    }
                    summary.eventsDrained += drained;
                    GAMEWIP_PROFILE_PLOT("Window events per pump", static_cast<std::int64_t>(drained));

                    const auto queue = borrowedWindow.eventQueueInfo();
                    summary.windowEventQueueDrops = std::max(summary.windowEventQueueDrops, queue.droppedEvents);
                    if(queue.droppedEvents > reportedDroppedEvents)
                    {
                        Logger::warn(
                            LogArea::Window,
                            Logger::record()
                                .field("events_dropped_total", queue.droppedEvents)
                                .field("queue_capacity", queue.capacity),
                            "Window event queue dropped events");
                        reportedDroppedEvents = queue.droppedEvents;
                    }
                });
            if(!windowStatus.ok())
            {
                Diagnostics::reportFailure(LogArea::Window, "Failed to read Main window events", windowStatus.status());
                return false;
            }

            if(update.value().inputCaptured)
            {
                const auto inputStatus = manager.withInput(
                    [&](const WindowManager::Types::InputContext &input)
                    {
                        ++summary.inputCaptures;
                        summary.inputEvents += input.frame.events().size();
                        summary.inputEventsDropped += input.frame.droppedEvents();
                        summary.inputObservationsDropped += input.frame.droppedObservations();
                        GAMEWIP_PROFILE_PLOT("Input events per capture", static_cast<std::int64_t>(input.frame.events().size()));
                        GAMEWIP_PROFILE_PLOT("Input event drops per capture", static_cast<std::int64_t>(input.frame.droppedEvents()));
                        GAMEWIP_PROFILE_PLOT(
                            "Input observation drops per capture",
                            static_cast<std::int64_t>(input.frame.droppedObservations()));

                        if(!inputDevicesLogged)
                        {
                            Diagnostics::logInputDevices(input.system, includeInputTraceDetails);
                            inputDevicesLogged = true;
                        }
                        for(const Input::Types::Event &event : input.frame.events())
                        {
                            if(event.kind == Input::Types::EventKind::DeviceConnected ||
                               event.kind == Input::Types::EventKind::DeviceDisconnected ||
                               event.kind == Input::Types::EventKind::DeviceChanged)
                            {
                                ++summary.deviceChanges;
                            }
                        }
                        GAMEWIP_PROFILE_ZONE("Log Input Events", Color::kInput);
                        Diagnostics::logInputEvents(
                            input.system,
                            input.frame,
                            includeInputTraceDetails,
                            includeInputControlEvents,
                            includeInputSensorEvents);
                    });
                if(!inputStatus.ok())
                {
                    Diagnostics::reportWarning(LogArea::Input, "Failed to inspect captured Input frame", inputStatus.status());
                }
            }

            if(update.value().actionProcessorsUpdated)
            {
                RuntimeInternal::reportActionRequests(manager, window, actions);
            }

            // Stop after the ordered Action barrier and request processing.
            if(actions.exitRequested())
            {
                break;
            }

            // Pace after this cycle's work so the next Tracy frame starts at the next work interval.
            {
                GAMEWIP_PROFILE_ZONE("Wait for runtime tick", Color::kWait);
                const auto waitStart = Clock::now();
                std::this_thread::sleep_until(nextUpdateAt);
                const std::chrono::duration<double, std::milli> waited = Clock::now() - waitStart;
                GAMEWIP_PROFILE_PLOT("Runtime wait (ms)", waited.count());

                summary.totalWaitMilliseconds += waited.count();
                summary.maximumWaitMilliseconds = std::max(summary.maximumWaitMilliseconds, waited.count());
            }

            nextUpdateAt += cadence;
            const auto cycleEnd = Clock::now();
            while(nextUpdateAt <= cycleEnd)
            {
                ++summary.skippedTicks;
                nextUpdateAt += cadence;
            }
        }

        return true;
    }
} // namespace GameWIP::Game::Runtime
