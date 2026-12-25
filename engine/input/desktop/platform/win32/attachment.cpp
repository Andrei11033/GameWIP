/// @file attachment.cpp
/// @brief Connects one Input session to multiple Desktop Win32 message streams.

#include "input/desktop/internal/attachment_state.h"
#include "input/desktop/platform/backend.h"

#include "desktop/native/win32.h"
#include "input/platform/win32/internal/attachment.h"

#include <algorithm>
#include <cstdint>
#include <new>
#include <utility>
#include <vector>

namespace GameWIP::Input::Desktop::Platform
{
    struct AttachmentData
    {
        struct WindowSurface
        {
            GameWIP::Desktop::Window *window = nullptr;
            HWND handle = nullptr;
            Types::SurfaceId surface{};
        };

        GameWIP::Input::Platform::Win32::Attachment input{};
        System *system = nullptr;
        std::vector<WindowSurface> windows{};
        HWND anchorHandle = nullptr;
        std::uint64_t nextSurfaceValue = 1;
    };

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        [[nodiscard]] GameWIP::Status::Types::Result<void> forwardWindowMessage(
            void *context,
            HWND handle,
            UINT message,
            WPARAM wParam,
            LPARAM lParam) noexcept
        {
            auto *attachment = static_cast<AttachmentData *>(context);
            if(attachment == nullptr || !attachment->input.isAttached())
            {
                return GameWIP::Status::Types::Result<void>::success();
            }

            const auto window = std::find_if(
                attachment->windows.begin(),
                attachment->windows.end(),
                [handle](const AttachmentData::WindowSurface &candidate)
                {
                    return candidate.handle == handle;
                });
            if(window == attachment->windows.end())
            {
                return GameWIP::Status::Types::Result<void>::success();
            }

            const auto result = attachment->input.handleMessage(
                static_cast<std::uint32_t>(message),
                static_cast<std::uint64_t>(wParam),
                static_cast<std::int64_t>(lParam),
                window->surface,
                static_cast<void *>(handle));
            return result.ok() ? GameWIP::Status::Types::Result<void>::success() : GameWIP::Status::Types::Result<void>::failure(result.status());
        }

        [[nodiscard]] Status detachSurface(AttachmentData &attachment, Types::SurfaceId surface) noexcept
        {
            const auto window = std::find_if(
                attachment.windows.begin(),
                attachment.windows.end(),
                [surface](const AttachmentData::WindowSurface &candidate)
                {
                    return candidate.surface == surface;
                });
            if(window == attachment.windows.end())
            {
                return Status(Code::NotFound);
            }

            const auto invalidationStatus = attachment.input.invalidateSurface(surface);
            if(!invalidationStatus.ok())
            {
                return invalidationStatus.status();
            }

            if(window->handle == attachment.anchorHandle && attachment.windows.size() > 1)
            {
                const auto replacement = std::find_if(
                    attachment.windows.begin(),
                    attachment.windows.end(),
                    [surface](const AttachmentData::WindowSurface &candidate)
                    {
                        return candidate.surface != surface;
                    });
                if(replacement == attachment.windows.end())
                {
                    return Status(Code::Unknown);
                }

                const auto rebindStatus = attachment.input.rebindWindow(*attachment.system, static_cast<void *>(replacement->handle));
                if(!rebindStatus.ok())
                {
                    return rebindStatus.status();
                }
                attachment.anchorHandle = replacement->handle;
            }

            const auto sinkResult = GameWIP::Desktop::Native::Win32::detachMessageSink(*window->window);
            if(!sinkResult.ok() && sinkResult.status().code() != Code::NotOpen)
            {
                return sinkResult.status();
            }

            attachment.windows.erase(window);
            return {};
        }
    } // namespace

    void AttachmentDataDeleter::operator()(AttachmentData *data) const noexcept
    {
        delete data;
    }

    /// ------------------------------------------------------------
    /// Attachment lifecycle
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<Types::SurfaceId> attach(
        Internal::AttachmentState &state,
        System &system,
        GameWIP::Desktop::Window &window) noexcept
    {
        if(state.platform != nullptr && (!state.platform->input.isAttached() || state.platform->windows.empty()))
        {
            const Status cleanupStatus = detach(state);
            if(!cleanupStatus.ok())
            {
                return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(cleanupStatus);
            }
        }

        AttachmentDataOwner created{};
        AttachmentData *attachment = state.platform.get();
        if(attachment != nullptr && attachment->system != &system)
        {
            return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(Status(Code::ResourceBusy));
        }
        if(attachment == nullptr)
        {
            created.reset(new (std::nothrow) AttachmentData{});
            attachment = created.get();
            if(attachment == nullptr)
            {
                return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(Status(Code::OutOfMemory));
            }
            attachment->system = &system;
        }

        const auto nativeHandle = GameWIP::Desktop::Native::Win32::getHandle(window);
        if(!nativeHandle.ok())
        {
            return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(nativeHandle.status());
        }
        if(nativeHandle.value().window == nullptr)
        {
            return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(Status(Code::NotOpen));
        }
        const HWND handle = nativeHandle.value().window;

        if(std::any_of(
               attachment->windows.begin(),
               attachment->windows.end(),
               [&window](const AttachmentData::WindowSurface &candidate)
               {
                   return candidate.window == &window;
               }))
        {
            return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(Status(Code::AlreadyOpen));
        }
        if(attachment->nextSurfaceValue == 0)
        {
            return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(Status(Code::SizeLimitExceeded));
        }

        const Types::SurfaceId surface{attachment->nextSurfaceValue++};
        try
        {
            attachment->windows.reserve(attachment->windows.size() + 1U);
        }
        catch(const std::bad_alloc &)
        {
            return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(Status(Code::OutOfMemory));
        }

        const bool firstWindow = attachment->windows.empty();
        if(firstWindow)
        {
            const auto inputResult = attachment->input.attach(system, static_cast<void *>(handle));
            if(!inputResult.ok())
            {
                return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(inputResult.status());
            }
            attachment->anchorHandle = handle;
        }

        attachment->windows.push_back({.window = &window, .handle = handle, .surface = surface});
        const auto sinkResult = GameWIP::Desktop::Native::Win32::attachMessageSink(window, &forwardWindowMessage, attachment);
        if(!sinkResult.ok())
        {
            attachment->windows.pop_back();
            if(firstWindow)
            {
                const Status rollbackStatus = attachment->input.detach().status();
                attachment->anchorHandle = nullptr;
                if(!rollbackStatus.ok())
                {
                    state.platform = std::move(created);
                    return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(rollbackStatus);
                }
            }
            return GameWIP::Status::Types::Result<Types::SurfaceId>::failure(sinkResult.status());
        }

        if(created != nullptr)
        {
            state.platform = std::move(created);
        }
        return GameWIP::Status::Types::Result<Types::SurfaceId>::success(surface);
    }

    Status detach(Internal::AttachmentState &state, Types::SurfaceId surface) noexcept
    {
        if(state.platform == nullptr)
        {
            return Status(Code::NotOpen);
        }

        const Status status = detachSurface(*state.platform, surface);
        if(!status.ok() && state.platform->windows.empty() && state.platform->input.isAttached())
        {
            const auto retryStatus = state.platform->input.detach();
            if(!retryStatus.ok())
            {
                return retryStatus.status();
            }
            state.platform.reset();
            return {};
        }
        if(status.ok() && state.platform->windows.empty())
        {
            const auto inputStatus = state.platform->input.detach();
            if(!inputStatus.ok())
            {
                return inputStatus.status();
            }
            state.platform->anchorHandle = nullptr;
            state.platform.reset();
        }
        return status;
    }

    Status detach(Internal::AttachmentState &state) noexcept
    {
        if(state.platform == nullptr)
        {
            return {};
        }

        AttachmentData &attachment = *state.platform;
        Status firstFailure{};
        while(!attachment.windows.empty())
        {
            const Types::SurfaceId surface = attachment.windows.back().surface;
            const Status status = detachSurface(attachment, surface);
            if(!status.ok())
            {
                if(firstFailure.ok())
                {
                    firstFailure = status;
                }
                break;
            }
        }

        if(attachment.windows.empty())
        {
            const auto inputResult = attachment.input.detach();
            if(!inputResult.ok() && firstFailure.ok())
            {
                firstFailure = inputResult.status();
            }
        }

        if(attachment.windows.empty() && !attachment.input.isAttached())
        {
            state.platform.reset();
        }

        return firstFailure;
    }

    bool isAttached(const Internal::AttachmentState &state) noexcept
    {
        return state.platform != nullptr && !state.platform->windows.empty() && state.platform->input.isAttached();
    }

    /// ------------------------------------------------------------
    /// Backend status and surface lookup
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> backends(const Internal::AttachmentState &state) noexcept
    {
        if(state.platform == nullptr)
        {
            return GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>>::failure(Status(Code::NotOpen));
        }

        return state.platform->input.backends();
    }

    Types::SurfaceId surfaceId(const Internal::AttachmentState &state, const GameWIP::Desktop::Window &window) noexcept
    {
        if(state.platform == nullptr)
        {
            return {};
        }
        const auto found = std::find_if(
            state.platform->windows.begin(),
            state.platform->windows.end(),
            [&window](const AttachmentData::WindowSurface &candidate)
            {
                return candidate.window == &window;
            });
        return found == state.platform->windows.end() ? Types::SurfaceId{} : found->surface;
    }
} // namespace GameWIP::Input::Desktop::Platform
