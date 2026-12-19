/// @file module.cpp
/// @brief Registers the Win32 HID backend module.

#include "input/backends/backend.h"
#include "input/backends/hid/win32/backend_policy.h"
#include "input/backends/hid/win32/internal/provider.h"

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_hid() noexcept;

namespace
{
    using GameWIP::Input::Internal::SystemState;
    using GameWIP::Input::Internal::Win32::AttachmentState;
    using GameWIP::Input::Types::BackendKind;
    using GameWIP::Status::Types::Code;
    using GameWIP::Status::Types::Status;

    [[nodiscard]] Status attachHid(SystemState &state, void *context) noexcept
    {
        if(context == nullptr)
        {
            return Status(Code::InvalidArgument);
        }
        return GameWIP::Input::Platform::Win32::attachHidAttachment(state, *static_cast<AttachmentState *>(context));
    }

    [[nodiscard]] Status handleHidMessage(
        SystemState &state,
        void *context,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept
    {
        if(context == nullptr)
        {
            return Status(Code::InvalidArgument);
        }
        return GameWIP::Input::Platform::Win32::handleHidAttachmentMessage(
            state,
            *static_cast<AttachmentState *>(context),
            message,
            wParam,
            lParam,
            outHandled);
    }

    [[nodiscard]] Status detachHid(SystemState &state, void *context) noexcept
    {
        if(context == nullptr)
        {
            return {};
        }
        return GameWIP::Input::Platform::Win32::detachHidAttachment(state, *static_cast<AttachmentState *>(context));
    }
} // namespace

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_hid() noexcept
{
    using namespace GameWIP::Input;
    return {
        .backend = Types::BackendKind::Win32Hid,
        .priorities = Internal::Backends::Hid::Win32::kPriorities,
        .platformAvailable = true,
        .initialize = &Platform::Win32::registerHidProvider,
        .attach = &attachHid,
        .handleMessage = &handleHidMessage,
        .detach = &detachHid,
    };
}
