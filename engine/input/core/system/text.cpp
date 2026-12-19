/// @file text.cpp
/// @brief Configures text observation for the current Input session.

#include "input/internal/system_state.h"
#include "input/internal/results.h"
#include "input/internal/helpers/system_operation.h"

#include <new>
#include <stdexcept>

namespace GameWIP::Input
{
    namespace
    {
        using StatusCode = GameWIP::Status::Types::Code;
        using OperationStatus = GameWIP::Status::Types::Status;
        namespace SystemHelpers = Internal::Helpers;
    } // namespace

    /// ------------------------------------------------------------
    /// Text input configuration
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> System::setTextEnabled(bool enabled) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::result(ownerStatus);
        }

        if(!enabled)
        {
            impl_->textEnabled = false;
            std::string{}.swap(impl_->pendingTextUtf8);
            return GameWIP::Status::Types::Result<void>::success();
        }

        try
        {
            impl_->pendingTextUtf8.reserve(impl_->configuration.maximumPendingTextBytes);
            impl_->textEnabled = true;
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<void> System::setMaximumPendingTextBytes(std::size_t maximumBytes) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::result(ownerStatus);
        }

        if(maximumBytes == 0)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::InvalidArgument));
        }

        if(impl_->pendingTextUtf8.size() > maximumBytes)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
        }

        try
        {
            if(impl_->textEnabled)
            {
                impl_->pendingTextUtf8.reserve(maximumBytes);
            }
            impl_->configuration.maximumPendingTextBytes = maximumBytes;
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

} // namespace GameWIP::Input
