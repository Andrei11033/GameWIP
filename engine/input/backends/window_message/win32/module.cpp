/// @file module.cpp
/// @brief Registers the Win32 window-message backend module.

#include "input/backends/backend.h"
#include "input/backends/window_message/win32/backend_policy.h"
#include "input/backends/window_message/win32/internal/provider.h"
#include "input/internal/provider_registry.h"
#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"

#include <new>

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_window_message() noexcept;

namespace
{
    using GameWIP::Input::Internal::SystemState;
    using GameWIP::Input::Internal::Win32::AttachmentState;
    using GameWIP::Input::Types::BackendKind;
    using GameWIP::Status::Types::Code;
    using GameWIP::Status::Types::Status;

    [[nodiscard]] Status attachWindowMessages(SystemState &state, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return Status(Code::InvalidArgument);
        }
        if(!GameWIP::Input::Internal::backendSelected(state.configuration, BackendKind::Win32WindowMessage))
        {
            return {};
        }

        try
        {
            attachment->windowMessages.enabled = true;
            GameWIP::Input::Platform::Win32::setBackendStatus(
                *attachment,
                BackendKind::Win32WindowMessage,
                GameWIP::Input::Types::BackendStatus::Enabled);
            GameWIP::Input::Platform::Win32::addDevice(
                state,
                *attachment,
                GameWIP::Input::Types::DeviceCategory::Pointer,
                0,
                "Window Pointer",
                {},
                true,
                GameWIP::Input::Types::SourceInfo{
                    .backend = BackendKind::Win32WindowMessage,
                    .backendName = "Win32 Window Messages",
                    .active = true,
                    .persistentKey =
                        "win32:window:pointer:" + std::to_string(GameWIP::Input::Platform::Win32::surfaceValue(attachment->windowHandle)),
                    .identityConfidence = GameWIP::Input::Types::IdentityConfidence::ConnectionPath,
                    .categories = GameWIP::Input::Types::DeviceCategory::Pointer,
                },
                {},
                GameWIP::Input::Types::IdentityConfidence::ConnectionPath,
                GameWIP::Input::Types::DeviceOrigin::OperatingSystemService,
                GameWIP::Input::Types::DeviceCategory::Pointer,
                GameWIP::Input::Types::ValueProvenance::NativeDecoded);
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

    [[nodiscard]] Status captureWindowMessages(SystemState &state, GameWIP::Input::Internal::BackendWriter &, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr || !attachment->windowMessages.enabled)
        {
            return {};
        }
        return GameWIP::Input::Platform::Win32::processWindowKeyboardTransitions(state, *attachment);
    }

    [[nodiscard]] Status detachWindowMessages(SystemState &, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment != nullptr)
        {
            attachment->windowMessages.enabled = false;
        }
        return {};
    }

    [[nodiscard]] Status handleWindowMessageModule(
        SystemState &state,
        void *context,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr || !attachment->windowMessages.enabled)
        {
            return {};
        }
        return GameWIP::Input::Platform::Win32::handleWindowMessage(state, *attachment, message, wParam, lParam, outHandled);
    }
} // namespace

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_window_message() noexcept
{
    return {
        .backend = GameWIP::Input::Types::BackendKind::Win32WindowMessage,
        .priorities = GameWIP::Input::Internal::Backends::WindowMessage::Win32::kPriorities,
        .platformAvailable = true,
        .requiresAttachment = true,
        .attach = &attachWindowMessages,
        .captureAttachment = &captureWindowMessages,
        .handleMessage = &handleWindowMessageModule,
        .detach = &detachWindowMessages,
    };
}
