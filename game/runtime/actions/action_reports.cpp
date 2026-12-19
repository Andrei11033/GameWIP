/// @file action_reports.cpp
/// @brief Reports requested Action profile diagnostics.

#include "runtime/actions/action_reports.h"

#include "desktop/dialogs.h"
#include "runtime/diagnostics/action_bindings.h"
#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"

#include "logger/logging.h"

namespace GameWIP::Game::Runtime::Internal
{
    void reportActionRequests(
        RuntimeActions &actions,
        GameWIP::Desktop::Window &window,
        const GameWIP::Input::Types::Frame &frame,
        std::span<const GameWIP::Input::Types::DeviceInfo> devices,
        GameWIP::Action::Types::Seconds elapsed)
    {
        using LogArea = GameWIP::Game::Logging::Area;
        static GameWIP::Desktop::ProgressDialog scalarMonitor;

        if(scalarMonitor.isOpen() && scalarMonitor.hasCancelRequest())
        {
            const auto closeStatus = scalarMonitor.close();
            if(!closeStatus.ok())
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Window, "Failed to close Scalar input monitor", closeStatus.status());
            }
        }

        // Advance an existing capture before starting another from this frame's F1 request.
        if(actions.bindingCaptureActive())
        {
            const auto captureStatus = actions.updateBindingCapture(frame, devices, elapsed);
            if(!captureStatus.ok())
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Runtime, "Binding capture failed", captureStatus.status());
            }
        }

        if(actions.takeBooleanRebindRequest())
        {
            const auto captureStatus = actions.startBooleanRebind(frame);
            if(!captureStatus.ok())
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Runtime, "Failed to start Boolean test rebind", captureStatus.status());
            }
        }

        if(actions.takeScalarRebindRequest())
        {
            const auto captureStatus = actions.startScalarRebind(frame);
            if(!captureStatus.ok())
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Runtime, "Failed to start Scalar test rebind", captureStatus.status());
            }
        }

        if(actions.takeScalarDisplayRequest())
        {
            GameWIP::Status::Types::Result<void> monitorStatus = GameWIP::Status::Types::Result<void>::success();
            if(scalarMonitor.isOpen())
            {
                monitorStatus = scalarMonitor.close();
            }
            else
            {
                static_cast<void>(scalarMonitor.close());
                monitorStatus = scalarMonitor.open({
                    .owner = &window,
                    .title = "GameWIP Input Monitor",
                    .heading = "Input test values",
                    .message = actions.scalarMonitorMessage(),
                    .presentationMode = GameWIP::Desktop::Types::Dialogs::Progress::Mode::Indeterminate,
                    .showProgressIndicator = false,
                    .cancelable = true,
                    .blocksOwner = false,
                });
            }
            if(!monitorStatus.ok())
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Window, "Failed to toggle Scalar input monitor", monitorStatus.status());
            }
        }

        if(scalarMonitor.isOpen())
        {
            const auto monitorUpdateStatus = scalarMonitor.setMessage(actions.scalarMonitorMessage());
            if(!monitorUpdateStatus.ok())
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(
                    LogArea::Window,
                    "Failed to update Scalar input monitor",
                    monitorUpdateStatus.status());
            }
        }

        if(actions.takeBindingReportRequest())
        {
            GameWIP::Game::RuntimeDiagnostics::logActionBindings(actions.bindings());
        }
    }
} // namespace GameWIP::Game::Runtime::Internal
