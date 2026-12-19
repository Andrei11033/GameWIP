/// @file module.cpp
/// @brief Registers the Win32 Precision Touchpad backend module.

#include "input/backends/backend.h"
#include "input/backends/precision_touchpad/win32/backend_policy.h"
#include "input/internal/provider_registry.h"
#include "input/platform/win32/internal/attachment_state.h"

#include <new>

#include <dbt.h>

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_precision_touchpad() noexcept;

namespace
{
    using GameWIP::Input::Internal::SystemState;
    using GameWIP::Input::Internal::Win32::AttachmentState;
    using GameWIP::Input::Types::BackendKind;
    using GameWIP::Input::Types::BackendStatus;
    using GameWIP::Status::Types::Code;
    using GameWIP::Status::Types::Status;

    [[nodiscard]] Status attachPrecisionTouchpad(SystemState &state, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return Status(Code::InvalidArgument);
        }
        if(!GameWIP::Input::Internal::backendSelected(state.configuration, BackendKind::Win32PrecisionTouchpad))
        {
            return {};
        }

        try
        {
            attachment->precisionTouchpad.enabled = true;
            const Status initialization = GameWIP::Input::Platform::Win32::initializePrecisionTouchpad(*attachment);
            if(initialization.code() == Code::Unsupported)
            {
                attachment->precisionTouchpad.enabled = false;
                GameWIP::Input::Platform::Win32::setBackendStatus(
                    *attachment,
                    BackendKind::Win32PrecisionTouchpad,
                    BackendStatus::Unavailable,
                    "Precision Touchpad APIs are unavailable on this Windows version");
                return {};
            }
            if(!initialization.ok())
            {
                attachment->precisionTouchpad.enabled = false;
                state.recordBackendFailure(
                    BackendKind::Win32PrecisionTouchpad,
                    std::nullopt,
                    "Precision Touchpad initialization failed",
                    initialization);
                GameWIP::Input::Platform::Win32::setBackendStatus(
                    *attachment,
                    BackendKind::Win32PrecisionTouchpad,
                    BackendStatus::Failed,
                    "Precision Touchpad initialization failed");
                return {};
            }

            const Status discoveryStatus = GameWIP::Input::Platform::Win32::startPrecisionTouchpadDiscovery(*attachment);
            if(!discoveryStatus.ok())
            {
                attachment->precisionTouchpad.enabled = false;
                state.recordBackendFailure(
                    BackendKind::Win32PrecisionTouchpad,
                    std::nullopt,
                    "Precision Touchpad discovery worker could not start",
                    discoveryStatus);
                const Status cleanupStatus = GameWIP::Input::Platform::Win32::shutdownPrecisionTouchpad(*attachment);
                GameWIP::Input::Platform::Win32::setBackendStatus(
                    *attachment,
                    BackendKind::Win32PrecisionTouchpad,
                    BackendStatus::Failed,
                    "Precision Touchpad discovery worker could not start");
                if(!cleanupStatus.ok())
                {
                    state.recordBackendFailure(
                        BackendKind::Win32PrecisionTouchpad,
                        std::nullopt,
                        "Precision Touchpad shutdown after worker startup failure failed",
                        cleanupStatus);
                }
                if(discoveryStatus.code() == Code::OutOfMemory)
                {
                    return discoveryStatus;
                }
                return {};
            }

            GameWIP::Input::Platform::Win32::setBackendStatus(*attachment, BackendKind::Win32PrecisionTouchpad, BackendStatus::Enabled);
            return {};
        }
        catch(const std::bad_alloc &)
        {
            return Status(Code::OutOfMemory);
        }
        catch(...)
        {
            return Status(Code::Unknown);
        }
    }

    [[nodiscard]] Status detachPrecisionTouchpad(SystemState &, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return {};
        }
        const Status shutdown = GameWIP::Input::Platform::Win32::shutdownPrecisionTouchpad(*attachment);
        if(shutdown.ok())
        {
            attachment->precisionTouchpad.enabled = false;
        }
        return shutdown;
    }

    [[nodiscard]] Status capturePrecisionTouchpad(SystemState &state, GameWIP::Input::Internal::BackendWriter &, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment != nullptr)
        {
            GameWIP::Input::Platform::Win32::capturePrecisionTouchpadDiscovery(state, *attachment);
        }
        return {};
    }

    [[nodiscard]] Status handlePrecisionTouchpadMessage(
        SystemState &state,
        void *context,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t,
        bool &outHandled) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr || !attachment->precisionTouchpad.enabled)
        {
            return {};
        }

        const bool pointerMessage = message == WM_POINTERDOWN || message == WM_POINTERUPDATE || message == WM_POINTERUP ||
                                    message == WM_POINTERCAPTURECHANGED || message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && wParam == 0);
        if(pointerMessage)
        {
            GameWIP::Input::Platform::Win32::processPrecisionTouchpadMessage(state, *attachment, message, wParam);
            return {};
        }

        const bool systemDeviceChange =
            message == WM_DEVICECHANGE && (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE || wParam == DBT_DEVNODES_CHANGED);
        const bool rawDeviceChange = message == WM_INPUT_DEVICE_CHANGE && (wParam == GIDC_ARRIVAL || wParam == GIDC_REMOVAL);
        if(systemDeviceChange || rawDeviceChange)
        {
            GameWIP::Input::Platform::Win32::requestPrecisionTouchpadRefresh(*attachment);
            outHandled = true;
        }
        return {};
    }
} // namespace

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_precision_touchpad() noexcept
{
    return {
        .backend = GameWIP::Input::Types::BackendKind::Win32PrecisionTouchpad,
        .priorities = GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32::kPriorities,
        .platformAvailable = true,
        .requiresAttachment = true,
        .attach = &attachPrecisionTouchpad,
        .captureAttachment = &capturePrecisionTouchpad,
        .handleMessage = &handlePrecisionTouchpadMessage,
        .detach = &detachPrecisionTouchpad,
    };
}
