/// @file queries.cpp
/// @brief Returns descriptors and health details from an open Input session.

#include "input/internal/system_state.h"
#include "input/internal/results.h"
#include "input/internal/helpers/system_operation.h"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <utility>

namespace GameWIP::Input
{
    namespace
    {
        using StatusCode = GameWIP::Status::Types::Code;
        using OperationStatus = GameWIP::Status::Types::Status;
        namespace SystemHelpers = Internal::Helpers;
    } // namespace

    /// ------------------------------------------------------------
    /// Descriptor and health queries
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::span<const Types::DeviceInfo>> System::devices() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::DeviceInfo>>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::DeviceInfo>>(ownerStatus);
        }

        try
        {
            return GameWIP::Status::Types::Result<std::span<const Types::DeviceInfo>>::success(impl_->publicDevices());
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<std::span<const Types::DeviceInfo>>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<const Types::DeviceInfo *> System::findDevice(Types::DeviceId id) const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<const Types::DeviceInfo *>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<const Types::DeviceInfo *>(ownerStatus);
        }

        if(!id.isValid())
        {
            return Internal::failedResult<const Types::DeviceInfo *>(SystemHelpers::makeStatus(StatusCode::InvalidArgument));
        }

        const std::size_t index = impl_->findDeviceIndex(id);
        if(index == impl_->devices.size() || impl_->devices[index].id != id)
        {
            return Internal::failedResult<const Types::DeviceInfo *>(SystemHelpers::makeStatus(StatusCode::NotFound));
        }

        try
        {
            const std::vector<Types::DeviceInfo> &devices = impl_->publicDevices();
            return GameWIP::Status::Types::Result<const Types::DeviceInfo *>::success(&devices[index]);
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<const Types::DeviceInfo *>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<const Types::ElementInfo *> System::findElement(Types::ElementId id) const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<const Types::ElementInfo *>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<const Types::ElementInfo *>(ownerStatus);
        }

        if(!id.isValid())
        {
            return Internal::failedResult<const Types::ElementInfo *>(SystemHelpers::makeStatus(StatusCode::InvalidArgument));
        }

        id = impl_->resolveElementId(id);
        id.device = impl_->resolveDeviceId(id.device);
        const std::size_t deviceIndex = impl_->findDeviceIndex(id.device);
        if(deviceIndex == impl_->devices.size())
        {
            return Internal::failedResult<const Types::ElementInfo *>(SystemHelpers::makeStatus(StatusCode::NotFound));
        }

        try
        {
            const std::vector<Types::DeviceInfo> &devices = impl_->publicDevices();
            const auto &elements = devices[deviceIndex].elements;
            const auto element = std::find_if(
                elements.begin(),
                elements.end(),
                [id](const Types::ElementInfo &candidate)
                {
                    return candidate.id == id;
                });
            if(element == elements.end())
            {
                return Internal::failedResult<const Types::ElementInfo *>(SystemHelpers::makeStatus(StatusCode::NotFound));
            }
            return GameWIP::Status::Types::Result<const Types::ElementInfo *>::success(&*element);
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<const Types::ElementInfo *>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<Types::Health> System::health() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<Types::Health>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<Types::Health>(ownerStatus);
        }

        return GameWIP::Status::Types::Result<Types::Health>::success(impl_->health);
    }

    GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> System::backends() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::vector<Types::BackendInfo>>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::vector<Types::BackendInfo>>(ownerStatus);
        }

        try
        {
            return GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>>::success(impl_->backendStatuses);
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<std::vector<Types::BackendInfo>>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<std::span<const Types::BackendFailureInfo>> System::backendFailures() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::BackendFailureInfo>>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::BackendFailureInfo>>(ownerStatus);
        }

        return GameWIP::Status::Types::Result<std::span<const Types::BackendFailureInfo>>::success(impl_->backendFailureDetails);
    }

    GameWIP::Status::Types::Result<std::span<const Types::DecoderFailureInfo>> System::decoderFailures() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::DecoderFailureInfo>>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::DecoderFailureInfo>>(ownerStatus);
        }

        std::span<const Types::DecoderFailureInfo> failures{};
        if(impl_->decoders != nullptr)
        {
            failures = impl_->decoders->failures();
        }
        return GameWIP::Status::Types::Result<std::span<const Types::DecoderFailureInfo>>::success(failures);
    }

    GameWIP::Status::Types::Result<std::string_view> System::decoderName(Types::DecoderId id) const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::string_view>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::string_view>(ownerStatus);
        }

        if(!id.isValid())
        {
            return Internal::failedResult<std::string_view>(SystemHelpers::makeStatus(StatusCode::InvalidArgument));
        }

        const std::string_view name = impl_->decoders == nullptr ? std::string_view{} : impl_->decoders->decoderName(id);
        if(name.empty())
        {
            return Internal::failedResult<std::string_view>(SystemHelpers::makeStatus(StatusCode::NotFound));
        }

        return GameWIP::Status::Types::Result<std::string_view>::success(name);
    }

    GameWIP::Status::Types::Result<std::span<const Types::InvalidReportFailureInfo>> System::invalidReportFailures() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::InvalidReportFailureInfo>>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::InvalidReportFailureInfo>>(ownerStatus);
        }

        return GameWIP::Status::Types::Result<std::span<const Types::InvalidReportFailureInfo>>::success(impl_->invalidReportFailures);
    }

    GameWIP::Status::Types::Result<Types::DeviceInfo> System::copyDeviceInfo(Types::DeviceId id) const noexcept
    {
        const auto sourceResult = findDevice(id);
        if(!sourceResult.ok())
        {
            return Internal::failedResult<Types::DeviceInfo>(sourceResult.status());
        }

        try
        {
            return GameWIP::Status::Types::Result<Types::DeviceInfo>::success(*sourceResult.value());
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<Types::DeviceInfo>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

} // namespace GameWIP::Input
