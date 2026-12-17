/// @file window_loop.cpp
/// @brief Pumps Window events, captures Input frames, and records loop telemetry.

#include "window_loop.h"

#include "runtime/actions/runtime_actions.h"
#include "runtime/diagnostics/action_bindings.h"
#include "runtime/diagnostics/input/event_format.h"
#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"
#include "runtime/profiling.h"

#include "logger/logging.h"
#include "logger/message_format.h"
#include "desktop/window/events.h"
#include "desktop/dialogs.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace
{
    namespace Color = GameWIP::Game::Runtime::Profiling::Color;
    namespace Logger = GameWIP::Logger;
    namespace Diagnostics = GameWIP::Game::RuntimeDiagnostics;
    namespace InputFormat = GameWIP::Game::RuntimeDiagnostics::InputEventFormat;
    namespace Dialogs = GameWIP::Desktop::Types::Dialogs;
    namespace Prompt = GameWIP::Desktop::Types::Dialogs::Prompt;
    namespace Progress = GameWIP::Desktop::Types::Dialogs::Progress;
    namespace Runtime = GameWIP::Game::Runtime;
    namespace Action = GameWIP::Action;
    using LogArea = GameWIP::Game::Logging::Area;

    struct ActionRequestEffects
    {
        // Test-action profile changes
        std::optional<Action::Types::Binding::Id> numericTestBinding{};
        bool testBindingsReplacedByChord = false;
    };

    [[nodiscard]] std::string bindingControlName(const Action::Types::Binding::Info &binding)
    {
        const auto *value = std::get_if<Action::Types::Binding::Value>(&binding.definition.source);
        if(value == nullptr)
        {
            return "numeric control";
        }

        const Action::Types::Binding::ElementSelector &element = value->control.element;
        if(element.standard.has_value())
        {
            return InputFormat::controlName(*element.standard);
        }
        if(element.hid.has_value())
        {
            return InputFormat::controlName(*element.hid);
        }
        if(element.persistentKey.has_value())
        {
            return *element.persistentKey;
        }
        return "numeric control";
    }

    [[nodiscard]] std::string_view bindingStatusName(Action::Types::Binding::Status status) noexcept
    {
        using BindingStatus = Action::Types::Binding::Status;
        switch(status)
        {
        case BindingStatus::Ready:
            return "Ready";
        case BindingStatus::Disabled:
            return "Disabled";
        case BindingStatus::ContextInactive:
            return "Context inactive";
        case BindingStatus::DeviceUnavailable:
            return "Device unavailable";
        case BindingStatus::ControlUnavailable:
            return "Control unavailable";
        case BindingStatus::WeakIdentity:
            return "Weak identity";
        case BindingStatus::Ambiguous:
            return "Ambiguous";
        case BindingStatus::Shadowed:
            return "Shadowed";
        }
        return "Unknown";
    }

    [[nodiscard]] std::string valueMonitorMessage(
        const Runtime::RuntimeActions &actions,
        Action::Types::Binding::Id binding,
        std::string_view controlName)
    {
        const Action::Types::ActionState *state = actions.testActionState();
        const std::string value = state == nullptr ? "unavailable" : InputFormat::value(state->value);
        return std::format(
            "Control: {}\nBinding: {}\nAction value: {}\nClose or cancel this window to stop monitoring.",
            controlName,
            bindingStatusName(actions.bindingStatus(binding)),
            value);
    }

    void closeValueMonitor(GameWIP::Desktop::ProgressDialog &monitor, std::optional<Action::Types::Binding::Id> &binding, std::string &controlName)
    {
        if(!monitor.isOpen())
        {
            binding.reset();
            controlName.clear();
            return;
        }

        const auto closeStatus = monitor.close();
        if(!closeStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not close the numeric value monitor", closeStatus.status());
            return;
        }

        binding.reset();
        controlName.clear();
        Logger::debug(LogArea::Runtime, "Numeric value monitor closed");
    }

    void beginValueMonitor(
        GameWIP::Desktop::Window &window,
        GameWIP::Desktop::ProgressDialog &monitor,
        Runtime::RuntimeActions &actions,
        const Action::Types::Binding::Info &binding,
        std::optional<Action::Types::Binding::Id> &monitoredBinding,
        std::string &controlName,
        std::chrono::steady_clock::time_point &nextUpdate)
    {
        monitoredBinding = binding.id;
        controlName = bindingControlName(binding);
        nextUpdate = std::chrono::steady_clock::now();
        if(monitor.isOpen())
        {
            return;
        }

        const std::string message = valueMonitorMessage(actions, binding.id, controlName);
        const auto openStatus = monitor.open({
            .owner = &window,
            .title = "GameWIP Input Monitor",
            .heading = "Numeric binding active",
            .message = message,
            .presentationMode = Progress::Mode::Indeterminate,
            .cancelable = true,
            .blocksOwner = false,
        });
        if(!openStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not open the numeric value monitor", openStatus.status());
            monitoredBinding.reset();
            controlName.clear();
            return;
        }

        Logger::info(LogArea::Runtime, "Numeric value monitor opened; close it to stop monitoring");
    }

    void updateValueMonitor(
        GameWIP::Desktop::ProgressDialog &monitor,
        Runtime::RuntimeActions &actions,
        std::optional<Action::Types::Binding::Id> &binding,
        std::string &controlName,
        std::chrono::steady_clock::time_point &nextUpdate)
    {
        if(!monitor.isOpen() || !binding.has_value())
        {
            return;
        }

        const auto bindings = actions.bindings();
        const auto currentBinding = std::find_if(
            bindings.begin(),
            bindings.end(),
            [&binding](const Action::Types::Binding::Info &candidate)
            {
                return candidate.id == *binding;
            });
        if(currentBinding == bindings.end())
        {
            closeValueMonitor(monitor, binding, controlName);
            return;
        }

        if(monitor.hasCancelRequest())
        {
            closeValueMonitor(monitor, binding, controlName);
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        if(now < nextUpdate)
        {
            return;
        }
        nextUpdate = now + std::chrono::milliseconds(100);

        const std::string message = valueMonitorMessage(actions, *binding, controlName);
        const auto updateStatus = monitor.setMessage(message);
        if(!updateStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not update the numeric value monitor", updateStatus.status());
            closeValueMonitor(monitor, binding, controlName);
        }
    }

    /// @brief Handles a rebind request and consumes its prompt input before returning to Action.
    void beginRequestedBindingCapture(
        GameWIP::Desktop::Window &window,
        GameWIP::Input::System &input,
        GameWIP::Input::Types::Frame &frame,
        GameWIP::Game::Runtime::RuntimeActions &actions,
        GameWIP::Game::Runtime::EventLoopSummary &summary,
        std::chrono::steady_clock::time_point &previousActionUpdateAt)
    {
        if(!actions.takeRebindRequest())
        {
            return;
        }

        constexpr Prompt::ButtonId kStartCapture{1};
        constexpr Prompt::ButtonId kCancelCapture{2};
        constexpr Prompt::OptionId kExitAction{1};
        constexpr Prompt::OptionId kTestAction{2};
        constexpr std::array buttons{
            Prompt::Button{.id = kStartCapture, .label = "Start capture", .description = "Begin listening for controls"},
            Prompt::Button{.id = kCancelCapture, .label = "Cancel", .description = "Keep the current bindings"},
        };
        constexpr std::array options{
            Prompt::Option{.id = kExitAction, .label = "Exit action"},
            Prompt::Option{.id = kTestAction, .label = "Test action"},
        };

        // Ask which action to edit and whether to replace or add a binding.
        const auto dialog = GameWIP::Desktop::Dialogs::showPrompt({
            .owner = &window,
            .title = "Rebind runtime action",
            .heading = "Choose an action and input",
            .message = "Select Start capture, then press a control/chord or move a numeric control after this prompt closes. Escape cancels. "
                       "Chords finish after release; numeric controls after settling (30-second limit).",
            .severity = Dialogs::Severity::Information,
            .buttons = buttons,
            .defaultButton = kStartCapture,
            .cancelButton = kCancelCapture,
            .options = options,
            .defaultOption = kExitAction,
            .checkBox = Prompt::CheckBox{.label = "Add as an alternative binding", .checked = false},
        });
        previousActionUpdateAt = std::chrono::steady_clock::now();
        if(!dialog.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not open the binding prompt", dialog.status());
            return;
        }

        // Consume prompt input before either starting capture or returning to the game loop.
        const auto baseline = input.capture(frame);
        if(!baseline.ok())
        {
            ++summary.inputCaptureFailures;
            Diagnostics::reportWarning(LogArea::Input, "Could not reset Input after the binding prompt", baseline.status());
            return;
        }

        ++summary.inputCaptures;
        summary.inputEvents += frame.events().size();
        summary.inputEventsDropped += frame.droppedEvents();
        summary.inputObservationsDropped += frame.droppedObservations();

        const auto devices = input.devices();
        if(!devices.ok())
        {
            Diagnostics::reportWarning(LogArea::Input, "Could not get devices after the binding prompt", devices.status());
            return;
        }

        const auto synchronizeStatus = actions.synchronizeInput(frame, devices.value());
        if(!synchronizeStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not synchronize Action after the binding prompt", synchronizeStatus.status());
            return;
        }

        const Prompt::Selection &selection = dialog.value();
        if(selection.outcome != Dialogs::Outcome::Accepted || selection.button != kStartCapture || !selection.option.has_value())
        {
            Logger::debug(LogArea::Runtime, "Binding capture cancelled");
            return;
        }

        const Runtime::RebindTarget target = *selection.option == kTestAction ? Runtime::RebindTarget::Test : Runtime::RebindTarget::Exit;
        const Runtime::BindingEditMode mode =
            selection.checkBoxChecked.value_or(false) ? Runtime::BindingEditMode::Add : Runtime::BindingEditMode::Replace;

        const auto captureStatus = actions.beginCapture(frame, target, mode);
        if(!captureStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not start binding capture", captureStatus.status());
            return;
        }

        const std::string_view actionName = target == Runtime::RebindTarget::Exit ? "Exit" : "Test action";
        const std::string_view editName = mode == Runtime::BindingEditMode::Add ? "add a binding to" : "replace bindings for";
        Logger::info(LogArea::Runtime, "Binding capture started (30 s): {} ({})", actionName, editName);
    }

    /// @brief Logs action-test events and one-shot profile/capture reports.
    [[nodiscard]] ActionRequestEffects logRuntimeActionRequests(GameWIP::Game::Runtime::RuntimeActions &actions)
    {
        ActionRequestEffects effects{};

        if(actions.takeCaptureProgressNotice())
        {
            Logger::debug(LogArea::Runtime, "Binding capture detected input; waiting for release or axis settling");
        }

        if(actions.takeTestActivation())
        {
            Logger::trace(LogArea::Runtime, "Test action activated");
        }

        if(actions.takeTestValueChange())
        {
            const GameWIP::Action::Types::ActionState *state = actions.testActionState();
            if(state != nullptr)
            {
                Logger::trace(LogArea::Runtime, "Test action value changed: {}", Logger::code(InputFormat::value(state->value)));
            }
        }

        if(actions.takeBindingReportRequest())
        {
            Diagnostics::logActionBindings(actions.bindings());
        }

        if(const auto notice = actions.takeCaptureNotice(); notice.has_value())
        {
            using CaptureState = GameWIP::Action::Types::Binding::CaptureState;
            switch(*notice)
            {
            case CaptureState::Captured:
            {
                const std::optional<Runtime::AppliedBinding> applied = actions.takeAppliedBinding();
                if(!applied.has_value())
                {
                    Logger::info(LogArea::Runtime, "Binding capture completed");
                    break;
                }

                const auto bindings = actions.bindings();
                const auto binding = std::find_if(
                    bindings.begin(),
                    bindings.end(),
                    [&applied](const GameWIP::Action::Types::Binding::Info &candidate)
                    {
                        return candidate.id == applied->id;
                    });
                if(binding == bindings.end())
                {
                    Logger::warn(LogArea::Runtime, "Captured binding is missing from the Action profile");
                    break;
                }

                if(binding->definition.actionKey == "app.test")
                {
                    if(std::holds_alternative<Action::Types::Binding::Value>(binding->definition.source))
                    {
                        effects.numericTestBinding = binding->id;
                    }
                    else if(applied->mode == Runtime::BindingEditMode::Replace)
                    {
                        effects.testBindingsReplacedByChord = true;
                    }
                }

                const std::string_view editMode = applied->mode == Runtime::BindingEditMode::Add ? "add" : "replace";
                Diagnostics::logAppliedActionBinding(*binding, editMode, applied->removedBindingCount);
                break;
            }
            case CaptureState::LimitReached:
                Logger::warn(LogArea::Runtime, "Binding capture reached its control limit");
                break;
            case CaptureState::Interrupted:
                Logger::warn(LogArea::Runtime, "Binding capture interrupted by an Input discontinuity");
                break;
            case CaptureState::TimedOut:
                Logger::info(LogArea::Runtime, "Binding capture timed out; profile unchanged");
                break;
            case CaptureState::Cancelled:
                Logger::debug(LogArea::Runtime, "Binding capture cancelled");
                break;
            case CaptureState::Waiting:
            case CaptureState::Collecting:
                break;
            }
        }

        if(const auto status = actions.takeCaptureBindingStatus(); status.has_value())
        {
            using BindingStatus = GameWIP::Action::Types::Binding::Status;
            if(*status == BindingStatus::WeakIdentity)
            {
                Logger::warn(LogArea::Runtime, "Binding saved with weak device identity; Action will keep it unresolved");
            }
            else if(*status == BindingStatus::Ambiguous)
            {
                Logger::warn(LogArea::Runtime, "Binding saved with an ambiguous selector; Action will keep it unresolved");
            }
        }

        return effects;
    }
} // namespace

namespace GameWIP::Game::Runtime
{
    /// ------------------------------------------------------------
    /// Event-loop summary
    /// ------------------------------------------------------------

    void logWindowEventLoopSummary(const Desktop::Window &window, const EventLoopSummary &summary, double elapsedSeconds, std::string_view outcome)
    {
        if(!Logger::shouldLog(Logger::Types::Level::Debug, LogArea::Window))
        {
            return;
        }

        const auto queue = window.eventQueueInfo();
        Logger::Record record = Logger::record();
        record.field("outcome", outcome)
            .field("window_events", summary.eventsDrained)
            .field("input_events", summary.inputEvents)
            .field("device_changes", summary.deviceChanges)
            .field("window_events_dropped", queue.droppedEvents)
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
    /// Window and Input pumping
    /// ------------------------------------------------------------

    bool pumpWindowEvents(
        Desktop::Window &window,
        Input::System &input,
        RuntimeActions &actions,
        Input::Types::Frame &inputFrame,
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
        auto nextPumpAt = Clock::now() + cadence;
        auto previousActionUpdateAt = Clock::now();
        Desktop::ProgressDialog valueMonitor;
        std::optional<Action::Types::Binding::Id> monitoredValueBinding{};
        std::string monitoredControlName;
        auto nextValueMonitorUpdate = Clock::time_point::min();

        while(true)
        {
            Desktop::Types::Events::PumpResult events = Desktop::Types::Events::PumpResult::success({});

            // Mark this frame before event processing and Input capture begin.
            GameWIP::Game::Runtime::Profiling::frameMark();
            GAMEWIP_PROFILE_ZONE("Runtime event cycle", Color::kFrame);

            if(!window.hasCloseRequest())
            {
                events = Desktop::Events::poll();
                ++summary.pumps;
                if(events.hasValue())
                {
                    summary.eventsDropped += events.value().eventsDropped;
                }
            }

            // Drain Window events before capturing Input for this tick.
            std::size_t drained = 0;
            {
                GAMEWIP_PROFILE_ZONE("Drain Window Events", Color::kFrame);
                Desktop::Types::Event event;
                while(window.popEvent(event))
                {
                    Diagnostics::logWindowEvent(event, includeWindowEventDetails);
                    ++drained;
                }
            }
            summary.eventsDrained += drained;
            GAMEWIP_PROFILE_PLOT("Window events per pump", static_cast<std::int64_t>(drained));

            // Report new queue drops once, with the current queue capacity.
            const auto queue = window.eventQueueInfo();
            if(queue.droppedEvents > reportedDroppedEvents)
            {
                const std::uint64_t droppedThisPump = events.hasValue() ? events.value().eventsDropped : 0;
                Logger::warn(
                    LogArea::Window,
                    Logger::record()
                        .field("events_dropped_this_pump", droppedThisPump)
                        .field("events_dropped_total", queue.droppedEvents)
                        .field("queue_capacity", queue.capacity),
                    "Window event queue dropped events");
                reportedDroppedEvents = queue.droppedEvents;
            }

            // Capture Input and report only the first failure until it resumes.
            const Input::Types::CaptureResult capture = [&]
            {
                GAMEWIP_PROFILE_ZONE("Capture Input Frame", Color::kInput);
                return input.capture(inputFrame);
            }();

            if(!capture.ok())
            {
                ++summary.inputCaptureFailures;
                if(!inputCaptureFailureReported)
                {
                    Diagnostics::reportWarning(LogArea::Input, "Input capture failed", capture.status());
                    inputCaptureFailureReported = true;
                }
            }
            else
            {
                // Report recovery after a failed capture.
                if(inputCaptureFailureReported)
                {
                    Logger::info(LogArea::Input, "Input capture resumed");
                    inputCaptureFailureReported = false;
                }

                // Update capture totals and profiling data.
                ++summary.inputCaptures;
                summary.inputEvents += inputFrame.events().size();
                summary.inputEventsDropped += inputFrame.droppedEvents();
                summary.inputObservationsDropped += inputFrame.droppedObservations();
                GAMEWIP_PROFILE_PLOT("Input events per capture", static_cast<std::int64_t>(inputFrame.events().size()));
                GAMEWIP_PROFILE_PLOT("Input event drops per capture", static_cast<std::int64_t>(inputFrame.droppedEvents()));
                GAMEWIP_PROFILE_PLOT("Input observation drops per capture", static_cast<std::int64_t>(inputFrame.droppedObservations()));

                // Evaluate the captured frame against the current device descriptors.
                const auto devices = input.devices();
                if(!devices.ok())
                {
                    Diagnostics::reportFailure(LogArea::Input, "Failed to get devices for Action update", devices.status());
                    return false;
                }

                const auto actionUpdateAt = Clock::now();
                const auto elapsed = std::chrono::duration_cast<GameWIP::Action::Types::Seconds>(actionUpdateAt - previousActionUpdateAt);
                previousActionUpdateAt = actionUpdateAt;

                const auto actionStatus = actions.update(inputFrame, devices.value(), elapsed);
                if(!actionStatus.ok())
                {
                    Diagnostics::reportFailure(LogArea::Runtime, "Action update failed", actionStatus.status());
                    return false;
                }

                // Count device changes in this frame.
                for(const Input::Types::Event &inputEvent : inputFrame.events())
                {
                    if(inputEvent.kind == Input::Types::EventKind::DeviceConnected ||
                       inputEvent.kind == Input::Types::EventKind::DeviceDisconnected || inputEvent.kind == Input::Types::EventKind::DeviceChanged)
                    {
                        ++summary.deviceChanges;
                    }
                }

                // Report the captured input events.
                {
                    GAMEWIP_PROFILE_ZONE("Log Input Events", Color::kInput);
                    Diagnostics::logInputEvents(input, inputFrame, includeInputTraceDetails, includeInputControlEvents, includeInputSensorEvents);
                }

                // Handle action reports and update the optional numeric binding monitor.
                const ActionRequestEffects actionEffects = logRuntimeActionRequests(actions);
                if(actionEffects.testBindingsReplacedByChord)
                {
                    closeValueMonitor(valueMonitor, monitoredValueBinding, monitoredControlName);
                }
                if(actionEffects.numericTestBinding.has_value())
                {
                    const auto bindings = actions.bindings();
                    const auto binding = std::find_if(
                        bindings.begin(),
                        bindings.end(),
                        [&actionEffects](const Action::Types::Binding::Info &candidate)
                        {
                            return candidate.id == *actionEffects.numericTestBinding;
                        });
                    if(binding != bindings.end())
                    {
                        beginValueMonitor(
                            window,
                            valueMonitor,
                            actions,
                            *binding,
                            monitoredValueBinding,
                            monitoredControlName,
                            nextValueMonitorUpdate);
                    }
                }
                updateValueMonitor(valueMonitor, actions, monitoredValueBinding, monitoredControlName, nextValueMonitorUpdate);

                // Reset prompt input before returning to the loop after a rebind request.
                beginRequestedBindingCapture(window, input, inputFrame, actions, summary, previousActionUpdateAt);
            }

            // Stop on a pump failure, an Action exit request, or a Window close request.
            if(!events.ok())
            {
                Diagnostics::reportFailure(LogArea::Window, "Event pump failed", events.status());
                return false;
            }

            if(window.hasCloseRequest() || actions.exitRequested())
            {
                break;
            }

            // Pace after this frame's work so the next Tracy frame starts at the next work interval.
            {
                GAMEWIP_PROFILE_ZONE("Wait for runtime tick", Color::kWait);
                const auto waitStart = Clock::now();
                std::this_thread::sleep_until(nextPumpAt);
                const std::chrono::duration<double, std::milli> waited = Clock::now() - waitStart;
                GAMEWIP_PROFILE_PLOT("Runtime wait (ms)", waited.count());

                summary.totalWaitMilliseconds += waited.count();
                summary.maximumWaitMilliseconds = std::max(summary.maximumWaitMilliseconds, waited.count());
            }

            nextPumpAt += cadence;
            const auto cycleEnd = Clock::now();
            while(nextPumpAt <= cycleEnd)
            {
                ++summary.skippedTicks;
                nextPumpAt += cadence;
            }
        }

        return true;
    }
} // namespace GameWIP::Game::Runtime
