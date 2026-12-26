/// @file action_reports.cpp
/// @brief Reports requested Action profile diagnostics.

#include "runtime/actions/action_reports.h"

#include "desktop/dialogs.h"
#include "runtime/diagnostics/action_bindings.h"
#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"

#include "logger/logging.h"

#include <optional>
#include <string>

namespace GameWIP::Game::Runtime::Internal
{
    namespace
    {
        GameWIP::Desktop::ProgressDialog scalarMonitor{};
        bool scalarMonitorWasOpen = false;
    } // namespace

    void reportActionRequests(
        GameWIP::WindowManager::Manager &manager,
        GameWIP::Desktop::Types::WindowId window,
        RuntimeActions &actions)
    {
        using LogArea = GameWIP::Game::Logging::Area;

        bool toggleScalarMonitor = false;
        std::string monitorMessage;
        const auto actionStatus = manager.withActionProcessor(
            window,
            [&](GameWIP::Action::Processor &processor, const GameWIP::WindowManager::Types::ActionContext &context)
            {
                // Advance an existing capture before starting another from this frame's request.
                if(actions.bindingCaptureActive())
                {
                    const auto captureStatus = actions.updateBindingCapture(
                        processor,
                        context.frame,
                        context.devices,
                        context.elapsed,
                        context.scope);
                    if(!captureStatus.ok())
                    {
                        GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Runtime, "Binding capture failed", captureStatus.status());
                    }
                }

                if(actions.takeBooleanRebindRequest())
                {
                    const auto captureStatus = actions.startBooleanRebind(processor, context.frame, context.scope);
                    if(!captureStatus.ok())
                    {
                        GameWIP::Game::RuntimeDiagnostics::reportWarning(
                            LogArea::Runtime,
                            "Failed to start Boolean test rebind",
                            captureStatus.status());
                    }
                }

                if(actions.takeScalarRebindRequest())
                {
                    const auto captureStatus = actions.startScalarRebind(processor, context.frame, context.scope);
                    if(!captureStatus.ok())
                    {
                        GameWIP::Game::RuntimeDiagnostics::reportWarning(
                            LogArea::Runtime,
                            "Failed to start Scalar test rebind",
                            captureStatus.status());
                    }
                }

                toggleScalarMonitor = actions.takeScalarDisplayRequest();
                if(scalarMonitorWasOpen || toggleScalarMonitor)
                {
                    monitorMessage = actions.scalarMonitorMessage(processor);
                }

                if(actions.takeBindingReportRequest())
                {
                    GameWIP::Game::RuntimeDiagnostics::logActionBindings(actions.bindings(processor));
                }
            });
        if(!actionStatus.ok())
        {
            GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Runtime, "Failed to process Action requests", actionStatus.status());
            return;
        }
        if(!scalarMonitorWasOpen && !toggleScalarMonitor)
        {
            return;
        }

        std::optional<GameWIP::Status::Types::Status> monitorFailure;
        const auto windowStatus = manager.withWindow(
            window,
            [&](GameWIP::Desktop::Window &borrowedWindow)
            {
                if(scalarMonitorWasOpen && !scalarMonitor.isOpen())
                {
                    scalarMonitorWasOpen = false;
                }
                if(scalarMonitor.isOpen() && scalarMonitor.hasCancelRequest())
                {
                    const auto closeStatus = scalarMonitor.close();
                    if(!closeStatus.ok())
                    {
                        monitorFailure = closeStatus.status();
                        return;
                    }
                    scalarMonitorWasOpen = false;
                }

                if(toggleScalarMonitor)
                {
                    if(scalarMonitor.isOpen())
                    {
                        const auto closeStatus = scalarMonitor.close();
                        if(!closeStatus.ok())
                        {
                            monitorFailure = closeStatus.status();
                            return;
                        }
                        scalarMonitorWasOpen = false;
                    }
                    else
                    {
                        const auto openStatus = scalarMonitor.open({
                            .owner = &borrowedWindow,
                            .title = "GameWIP Input Monitor",
                            .heading = "Input test values",
                            .message = monitorMessage,
                            .presentationMode = GameWIP::Desktop::Types::Dialogs::Progress::Mode::Indeterminate,
                            .showProgressIndicator = false,
                            .cancelable = true,
                            .blocksOwner = false,
                        });
                        if(!openStatus.ok())
                        {
                            monitorFailure = openStatus.status();
                            return;
                        }
                        scalarMonitorWasOpen = true;
                    }
                }

                if(scalarMonitor.isOpen() && scalarMonitorWasOpen)
                {
                    const auto updateStatus = scalarMonitor.setMessage(monitorMessage);
                    if(!updateStatus.ok())
                    {
                        monitorFailure = updateStatus.status();
                    }
                }
            });
        if(!windowStatus.ok())
        {
            GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Window, "Failed to update Scalar input monitor", windowStatus.status());
        }
        else if(monitorFailure.has_value())
        {
            GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Window, "Failed to update Scalar input monitor", *monitorFailure);
        }
    }

    void closeActionReports(GameWIP::WindowManager::Manager &manager, GameWIP::Desktop::Types::WindowId window)
    {
        using LogArea = GameWIP::Game::Logging::Area;
        std::optional<GameWIP::Status::Types::Status> monitorFailure;
        const auto windowStatus = manager.withWindow(
            window,
            [&](GameWIP::Desktop::Window &)
            {
                if(scalarMonitor.isOpen())
                {
                    const auto closeStatus = scalarMonitor.close();
                    if(!closeStatus.ok())
                    {
                        monitorFailure = closeStatus.status();
                        return;
                    }
                }
                scalarMonitorWasOpen = false;
            });
        if(!windowStatus.ok())
        {
            GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Window, "Failed to close Scalar input monitor", windowStatus.status());
        }
        else if(monitorFailure.has_value())
        {
            GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Window, "Failed to close Scalar input monitor", *monitorFailure);
        }
    }
} // namespace GameWIP::Game::Runtime::Internal
