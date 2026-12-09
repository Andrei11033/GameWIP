/// @file attachment.cpp
/// @brief Connects Input's Win32 backend to Desktop's Win32 message stream.

#include "input/desktop/internal/attachment_state.h"
#include "input/desktop/platform/backend.h"

#include "desktop/native/win32.h"
#include "input/platform/win32/internal/attachment.h"

#include <cstdint>
#include <new>
#include <utility>
#include <vector>

namespace GameWIP::Input::Desktop::Platform
{
    struct AttachmentData
    {
        // Input backend and borrowed Desktop target
        GameWIP::Input::Platform::Win32::Attachment input{};
        GameWIP::Desktop::Window *window = nullptr;
    };

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        /// @brief Forwards Desktop messages to an active Win32 Input backend.
        [[nodiscard]] GameWIP::Status::Types::Result<void> forwardWindowMessage(
            void *context,
            HWND,
            UINT message,
            WPARAM wParam,
            LPARAM lParam) noexcept
        {
            auto *attachment = static_cast<AttachmentData *>(context);
            if(attachment == nullptr || !attachment->input.isAttached())
            {
                return GameWIP::Status::Types::Result<void>::success();
            }

            const auto result = attachment->input.handleMessage(
                static_cast<std::uint32_t>(message),
                static_cast<std::uint64_t>(wParam),
                static_cast<std::int64_t>(lParam));
            return result.ok() ? GameWIP::Status::Types::Result<void>::success() : GameWIP::Status::Types::Result<void>::failure(result.status());
        }
    } // namespace

    void AttachmentDataDeleter::operator()(AttachmentData *data) const noexcept
    {
        delete data;
    }

    /// ------------------------------------------------------------
    /// Attachment lifecycle
    /// ------------------------------------------------------------

    Status attach(Internal::AttachmentState &state, System &system, GameWIP::Desktop::Window &window) noexcept
    {
        // Reject duplicate attachment and clear a stale closed-window binding.
        if(state.platform != nullptr)
        {
            if(state.platform->input.isAttached())
            {
                return Status(Code::AlreadyOpen);
            }

            const Status detachStatus = detach(state);
            if(!detachStatus.ok())
            {
                return detachStatus;
            }
        }

        // Allocate platform state before acquiring native resources.
        AttachmentDataOwner attachment{new (std::nothrow) AttachmentData{}};
        if(attachment == nullptr)
        {
            return Status(Code::OutOfMemory);
        }

        // Resolve the native window and attach Input's selected backends.
        const auto nativeHandle = GameWIP::Desktop::Native::Win32::getHandle(window);
        if(!nativeHandle.ok())
        {
            return nativeHandle.status();
        }

        if(nativeHandle.value().window == nullptr)
        {
            return Status(Code::NotOpen);
        }

        const auto inputResult = attachment->input.attach(system, static_cast<void *>(nativeHandle.value().window));
        if(!inputResult.ok())
        {
            return inputResult.status();
        }

        // Register message forwarding only after Input has attached successfully.
        const auto sinkResult = GameWIP::Desktop::Native::Win32::attachMessageSink(window, &forwardWindowMessage, attachment.get());
        if(!sinkResult.ok())
        {
            const Status rollbackStatus = attachment->input.detach().status();
            return rollbackStatus.ok() ? sinkResult.status() : rollbackStatus;
        }

        attachment->window = &window;
        state.platform = std::move(attachment);
        return {};
    }

    Status detach(Internal::AttachmentState &state) noexcept
    {
        if(state.platform == nullptr)
        {
            return {};
        }

        AttachmentData &attachment = *state.platform;
        Status firstFailure{};

        // Remove Desktop's callback before releasing its borrowed context.
        if(attachment.window != nullptr)
        {
            const auto sinkResult = GameWIP::Desktop::Native::Win32::detachMessageSink(*attachment.window);
            if(sinkResult.ok() || sinkResult.status().code() == Code::NotOpen)
            {
                attachment.window = nullptr;
            }
            else
            {
                firstFailure = sinkResult.status();
            }
        }

        // Detach Input even if Desktop could not remove its message sink.
        const auto inputResult = attachment.input.detach();
        if(!inputResult.ok() && firstFailure.ok())
        {
            firstFailure = inputResult.status();
        }

        // Retain state only while a native callback or Input session remains active.
        if(attachment.window == nullptr && !attachment.input.isAttached())
        {
            state.platform.reset();
        }

        return firstFailure;
    }

    bool isAttached(const Internal::AttachmentState &state) noexcept
    {
        return state.platform != nullptr && state.platform->window != nullptr && state.platform->input.isAttached();
    }

    /// ------------------------------------------------------------
    /// Backend status and text surface
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> backends(const Internal::AttachmentState &state) noexcept
    {
        if(state.platform == nullptr)
        {
            return GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>>::failure(Status(Code::NotOpen));
        }

        return state.platform->input.backends();
    }

    Types::SurfaceId surfaceId(const Internal::AttachmentState &state) noexcept
    {
        return isAttached(state) ? state.platform->input.surfaceId() : Types::SurfaceId{};
    }
} // namespace GameWIP::Input::Desktop::Platform
