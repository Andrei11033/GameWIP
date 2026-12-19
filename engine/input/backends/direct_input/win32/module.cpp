/// @file module.cpp
/// @brief Registers the Win32 DirectInput backend module.

#include "input/backends/backend.h"
#include "input/backends/direct_input/win32/backend_policy.h"
#include "input/internal/provider_registry.h"
#include "input/platform/win32/internal/attachment_state.h"

#include <new>

#include <dbt.h>

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_direct_input() noexcept;

namespace
{
    using GameWIP::Input::Internal::SystemState;
    using GameWIP::Input::Internal::Win32::AttachmentState;
    using GameWIP::Input::Types::BackendKind;
    using GameWIP::Status::Types::Code;
    using GameWIP::Status::Types::Status;

    [[nodiscard]] Status attachDirectInput(SystemState &state, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return Status(Code::InvalidArgument);
        }
        if(!GameWIP::Input::Internal::backendSelected(state.configuration, BackendKind::DirectInput))
        {
            return {};
        }

        try
        {
            attachment->directInput.enabled = true;
            const Status initialization = GameWIP::Input::Platform::Win32::initializeDirectInput(*attachment);
            if(!initialization.ok())
            {
                attachment->directInput.enabled = false;
                if(initialization.code() == Code::Unsupported)
                {
                    GameWIP::Input::Platform::Win32::setBackendStatus(
                        *attachment,
                        BackendKind::DirectInput,
                        GameWIP::Input::Types::BackendStatus::Unavailable,
                        "DirectInput runtime not found");
                    return {};
                }

                state.recordBackendFailure(BackendKind::DirectInput, std::nullopt, "DirectInput initialization failed", initialization);
                GameWIP::Input::Platform::Win32::setBackendStatus(
                    *attachment,
                    BackendKind::DirectInput,
                    GameWIP::Input::Types::BackendStatus::Failed,
                    "DirectInput initialization failed");
                return {};
            }

            GameWIP::Input::Platform::Win32::setBackendStatus(*attachment, BackendKind::DirectInput, GameWIP::Input::Types::BackendStatus::Enabled);
            const Status enumeration = GameWIP::Input::Platform::Win32::enumerateDirectInputDevices(*attachment, state);
            if(!enumeration.ok())
            {
                state.recordBackendFailure(BackendKind::DirectInput, std::nullopt, "DirectInput device enumeration failed", enumeration);
                GameWIP::Input::Platform::Win32::setBackendStatus(
                    *attachment,
                    BackendKind::DirectInput,
                    GameWIP::Input::Types::BackendStatus::Failed,
                    "DirectInput device enumeration failed");
            }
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

    [[nodiscard]] Status captureDirectInput(SystemState &state, GameWIP::Input::Internal::BackendWriter &, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr || !attachment->directInput.enabled)
        {
            return {};
        }
        return GameWIP::Input::Platform::Win32::pollDirectInput(*attachment, state);
    }

    [[nodiscard]] Status detachDirectInput(SystemState &, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment != nullptr)
        {
            GameWIP::Input::Platform::Win32::shutdownDirectInput(*attachment);
            attachment->directInput.enabled = false;
        }
        return {};
    }

    [[nodiscard]] Status handleDirectInputMessage(
        SystemState &state,
        void *context,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t,
        bool &outHandled) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr || !attachment->directInput.enabled)
        {
            return {};
        }

        const bool systemDeviceChange =
            message == WM_DEVICECHANGE && (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE || wParam == DBT_DEVNODES_CHANGED);
        const bool rawDeviceArrival = message == WM_INPUT_DEVICE_CHANGE && wParam == GIDC_ARRIVAL;
        if(!systemDeviceChange && !rawDeviceArrival)
        {
            return {};
        }

        const Status enumeration = GameWIP::Input::Platform::Win32::enumerateDirectInputDevices(*attachment, state);
        if(!enumeration.ok())
        {
            state.recordBackendFailure(
                BackendKind::DirectInput,
                std::nullopt,
                "DirectInput device enumeration failed after device change",
                enumeration);
        }
        outHandled = true;
        return {};
    }
} // namespace

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_direct_input() noexcept
{
    return {
        .backend = GameWIP::Input::Types::BackendKind::DirectInput,
        .priorities = GameWIP::Input::Internal::Backends::DirectInput::Win32::kPriorities,
        .platformAvailable = true,
        .requiresAttachment = true,
        .attach = &attachDirectInput,
        .captureAttachment = &captureDirectInput,
        .handleMessage = &handleDirectInputMessage,
        .detach = &detachDirectInput,
    };
}
