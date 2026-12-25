/// @file attachment.cpp
/// @brief Implements the platform-neutral Input Desktop attachment API.

#include "input/desktop/attachment.h"

#include "input/desktop/internal/attachment_state.h"
#include "input/desktop/platform/backend.h"
#include "input/internal/results.h"

#include <new>

namespace GameWIP::Input
{
    Attachment::Attachment() noexcept
        : impl_(new (std::nothrow) Desktop::Internal::AttachmentState{})
    {
    }

    Attachment::~Attachment() noexcept
    {
        const auto detachResult = detach();
        if(!detachResult.ok() && impl_ != nullptr && impl_->platform != nullptr)
        {
            // Preserve callback state when native unregistration cannot be confirmed.
            [[maybe_unused]] auto *const abandoned = impl_.release();
        }
    }

    GameWIP::Status::Types::Result<Types::SurfaceId> Attachment::attach(System &system, GameWIP::Desktop::Window &window) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<Types::SurfaceId>(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }

        return Desktop::Platform::attach(*impl_, system, window);
    }

    GameWIP::Status::Types::Result<void> Attachment::detach(Types::SurfaceId surface) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }

        return Internal::result(Desktop::Platform::detach(*impl_, surface));
    }

    GameWIP::Status::Types::Result<void> Attachment::detach() noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }

        return Internal::result(Desktop::Platform::detach(*impl_));
    }

    bool Attachment::isAttached() const noexcept
    {
        return impl_ != nullptr && Desktop::Platform::isAttached(*impl_);
    }

    GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> Attachment::backends() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::vector<Types::BackendInfo>>(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }

        return Desktop::Platform::backends(*impl_);
    }

    Types::SurfaceId Attachment::surfaceId(const GameWIP::Desktop::Window &window) const noexcept
    {
        return impl_ == nullptr ? Types::SurfaceId{} : Desktop::Platform::surfaceId(*impl_, window);
    }
} // namespace GameWIP::Input
