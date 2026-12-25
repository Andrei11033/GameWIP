/// @file attachment.cpp
/// @brief Implements the Win32 Input attachment lifecycle and backend polling.

#include "input/platform/win32/internal/attachment.h"

#include "input/internal/backend_writer.h"
#include "input/internal/results.h"
#include "input/internal/provider_registry.h"
#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/platform/win32/internal/helpers/raw_input_packet.h"

#include <algorithm>
#include <atomic>
#include <new>
#include <string>
#include <utility>

#include <hidusage.h>

namespace GameWIP::Input::Platform::Win32
{
    namespace
    {
        std::atomic<AttachmentState *> processAttachmentOwner{nullptr};

        [[nodiscard]] std::shared_ptr<AttachmentState> makeAttachmentState() noexcept
        {
            try
            {
                return std::make_shared<AttachmentState>();
            }
            catch(const std::bad_alloc &)
            {
                return {};
            }
        }

        [[nodiscard]] GameWIP::Status::Types::Status detachBackendModules(AttachmentState &attachment) noexcept
        {
            if(attachment.state == nullptr)
            {
                return {};
            }

            const std::span<const Internal::Backends::Module> modules = Internal::Backends::modules();
            for(std::size_t index = modules.size(); index > 0;)
            {
                const Internal::Backends::Module &module = modules[--index];
                if(!module.platformAvailable || module.detach == nullptr)
                {
                    continue;
                }

                const GameWIP::Status::Types::Status detachStatus = module.detach(*attachment.state, &attachment);
                if(!detachStatus.ok())
                {
                    return detachStatus;
                }
            }
            return {};
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Backend selection and status
    /// ------------------------------------------------------------

    void setBackendStatus(AttachmentState &attachment, Types::BackendKind backend, Types::BackendStatus statusValue, std::string_view detail)
    {
        const auto entry = std::find_if(
            attachment.backendStatuses.begin(),
            attachment.backendStatuses.end(),
            [backend](const Types::BackendInfo &candidate)
            {
                return candidate.backend == backend;
            });
        if(entry != attachment.backendStatuses.end())
        {
            entry->status = statusValue;
            entry->detail.assign(detail);
        }

        if(attachment.state != nullptr)
        {
            const GameWIP::Status::Types::Status updateStatus = Internal::setBackendStatus(*attachment.state, backend, statusValue, detail);
            if(!updateStatus.ok())
            {
                throw std::bad_alloc{};
            }
        }
    }

    static void resetAttachmentBackendStatuses(AttachmentState &attachment) noexcept
    {
        if(attachment.state == nullptr)
        {
            return;
        }

        for(Types::BackendInfo &backend : attachment.backendStatuses)
        {
            backend.status = Internal::backendSelected(attachment.state->configuration, backend.backend) ? Types::BackendStatus::NotAttached
                                                                                                         : Types::BackendStatus::Disabled;
            backend.detail.clear();

            const auto systemBackend = std::find_if(
                attachment.state->backendStatuses.begin(),
                attachment.state->backendStatuses.end(),
                [&backend](const Types::BackendInfo &candidate)
                {
                    return candidate.backend == backend.backend;
                });
            if(systemBackend != attachment.state->backendStatuses.end())
            {
                systemBackend->status = backend.status;
                systemBackend->detail.clear();
            }
        }
    }

    /// ------------------------------------------------------------
    /// Attachment lifecycle
    /// ------------------------------------------------------------

    Attachment::Attachment() noexcept
        : impl_(makeAttachmentState())
    {
    }

    Attachment::~Attachment() noexcept
    {
        if(impl_ != nullptr)
        {
            (void)detach();
        }
    }

    GameWIP::Status::Types::Result<void> Attachment::attach(System &system, void *windowHandle) noexcept
    {
        return GameWIP::Input::Internal::result(attachStatus(system, windowHandle));
    }

    GameWIP::Status::Types::Result<void> Attachment::rebindWindow(System &system, void *windowHandle) noexcept
    {
        if(impl_ == nullptr)
        {
            return GameWIP::Input::Internal::result(status(Code::OutOfMemory));
        }
        if(!impl_->attached || impl_->system != &system)
        {
            return GameWIP::Input::Internal::result(status(Code::NotOpen));
        }
        if(windowHandle == nullptr)
        {
            return GameWIP::Input::Internal::result(status(Code::InvalidArgument));
        }
        if(!system.ownedByCurrentThread())
        {
            return GameWIP::Input::Internal::result(status(Code::ResourceBusy));
        }
        if(impl_->windowHandle == windowHandle)
        {
            return GameWIP::Status::Types::Result<void>::success();
        }

        void *const previousWindow = impl_->windowHandle;
        const GameWIP::Status::Types::Status detachStatusValue = detachStatus();
        if(!detachStatusValue.ok())
        {
            return GameWIP::Input::Internal::result(detachStatusValue);
        }

        const GameWIP::Status::Types::Status rebindStatus = attachStatus(system, windowHandle);
        if(rebindStatus.ok())
        {
            return GameWIP::Status::Types::Result<void>::success();
        }

        // The original HWND is still borrowed by InputDesktop until it commits the surface detach.
        const GameWIP::Status::Types::Status restoreStatus = attachStatus(system, previousWindow);
        return GameWIP::Input::Internal::result(restoreStatus.ok() ? rebindStatus : restoreStatus);
    }

    GameWIP::Status::Types::Result<void> Attachment::detach() noexcept
    {
        return GameWIP::Input::Internal::result(detachStatus());
    }

    GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> Attachment::backends() const noexcept
    {
        std::vector<Types::BackendInfo> result;
        const GameWIP::Status::Types::Status operationStatus = backendsStatus(result);
        if(!operationStatus.ok())
        {
            return GameWIP::Input::Internal::failedResult<std::vector<Types::BackendInfo>>(operationStatus);
        }
        return GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>>::success(std::move(result));
    }

    GameWIP::Status::Types::Status Attachment::attachStatus(System &system, void *windowHandle) noexcept
    {
        // Validate the attachment target and Input session.
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        if(impl_->attached)
        {
            return impl_->system == &system ? status(Code::AlreadyOpen) : status(Code::ResourceBusy);
        }

        if(windowHandle == nullptr)
        {
            return status(Code::InvalidArgument);
        }

        if(!system.isOpen())
        {
            return status(Code::NotOpen);
        }

        if(!system.ownedByCurrentThread())
        {
            return status(Code::ResourceBusy);
        }

        if(impl_->providerToken != 0)
        {
            return status(Code::AlreadyOpen);
        }

        // Claim the process-wide Win32 attachment slot.
        AttachmentState *expected = nullptr;
        if(!processAttachmentOwner.compare_exchange_strong(expected, impl_.get(), std::memory_order_acq_rel))
        {
            return status(Code::ResourceBusy);
        }

        try
        {
            // Bind the attachment to the session and window.
            impl_->system = &system;
            impl_->state = system.impl_.get();
            impl_->windowHandle = windowHandle;
            impl_->attached = true;

            // Prepare status entries from the build-generated backend catalog.
            impl_->backendStatuses.clear();
            for(const Internal::Backends::Module &module : Internal::Backends::modules())
            {
                if(!module.requiresAttachment)
                {
                    continue;
                }

                const bool selected = Internal::backendSelected(system.impl_->configuration, module.backend);
                const Types::BackendStatus backendStatus = !selected                   ? Types::BackendStatus::Disabled
                                                           : !module.platformAvailable ? Types::BackendStatus::Unsupported
                                                                                       : Types::BackendStatus::NotAttached;
                const std::string_view detail =
                    !selected ? std::string_view{}
                              : (!module.platformAvailable ? module.unavailableDetail : std::string_view{"Requires Input::Attachment"});
                impl_->backendStatuses.push_back({.backend = module.backend, .status = backendStatus, .detail = std::string(detail)});
            }

            // Retain attachment state before acquiring native resources.
            const auto provider = Internal::registerProvider(
                *system.impl_,
                Internal::Backends::Hooks{
                    .capture = &Attachment::captureProvider,
                    .stop = &Attachment::stopProvider,
                    .failureContext = "Input attachment capture failed",
                    .context = impl_.get(),
                },
                impl_);
            if(!provider.ok())
            {
                const GameWIP::Status::Types::Status &providerStatus = provider.status();
                const GameWIP::Status::Types::Status rollbackStatus = detachStatus();
                return rollbackStatus.ok() ? providerStatus : rollbackStatus;
            }
            impl_->providerToken = provider.value();

            // Let each selected module acquire its own attachment resources.
            for(const Internal::Backends::Module &module : Internal::Backends::modules())
            {
                if(!module.platformAvailable || module.attach == nullptr || !Internal::backendSelected(system.impl_->configuration, module.backend))
                {
                    continue;
                }

                const GameWIP::Status::Types::Status moduleStatus = module.attach(*system.impl_, impl_.get());
                if(moduleStatus.ok())
                {
                    continue;
                }
                if(moduleStatus.code() == Code::OutOfMemory)
                {
                    const GameWIP::Status::Types::Status rollbackStatus = detachStatus();
                    return rollbackStatus.ok() ? moduleStatus : rollbackStatus;
                }

                system.impl_->recordBackendFailure(module.backend, std::nullopt, "Backend attachment failed", moduleStatus);
                const GameWIP::Status::Types::Diagnostic *diagnostic = moduleStatus.diagnostic();
                const std::string_view detail = diagnostic == nullptr ? std::string_view{"Backend attachment failed"} : diagnostic->message;
                setBackendStatus(*impl_, module.backend, Types::BackendStatus::Failed, detail);
            }
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            // Reuse detach cleanup to invalidate every source published so far.
            const GameWIP::Status::Types::Status cleanupStatus = detachStatus();
            return cleanupStatus.ok() ? status(Code::OutOfMemory) : cleanupStatus;
        }
    }

    GameWIP::Status::Types::Status Attachment::detachStatus() noexcept
    {
        // Ignore repeated detach requests.
        if(impl_ == nullptr || !impl_->attached)
        {
            return GameWIP::Status::Types::Status{};
        }

        if(impl_->system != nullptr && impl_->system->isOpen())
        {
            const GameWIP::Status::Types::Status ownerStatus = checkAttached(*impl_);
            if(!ownerStatus.ok())
            {
                return ownerStatus;
            }
        }

        // Keep the attachment alive if any backend needs to retry native cleanup.
        const GameWIP::Status::Types::Status backendStatus = detachBackendModules(*impl_);
        if(!backendStatus.ok())
        {
            return backendStatus;
        }

        if(impl_->system != nullptr && impl_->system->isOpen())
        {
            // Publish disconnects and unregister the capture provider.
            for(DeviceBinding &device : impl_->devices)
            {
                invalidateDevice(*impl_->system->impl_, *impl_, device, Types::EventCause::Disconnected);
            }

            if(impl_->providerToken != 0)
            {
                const GameWIP::Status::Types::Status providerStatus = Internal::unregisterProvider(*impl_->system->impl_, impl_->providerToken);
                if(!providerStatus.ok() && providerStatus.code() != Code::NotFound)
                {
                    return providerStatus;
                }
                impl_->providerToken = 0;
            }
        }

        resetAttachmentBackendStatuses(*impl_);

        AttachmentState *owner = impl_.get();
        processAttachmentOwner.compare_exchange_strong(owner, nullptr, std::memory_order_acq_rel);

        // Clear attachment state.
        impl_->system = nullptr;
        impl_->state = nullptr;
        impl_->windowHandle = nullptr;
        impl_->attached = false;
        impl_->devices.clear();
        impl_->windowMessages.pendingHighSurrogate = 0;

        return GameWIP::Status::Types::Status{};
    }

    bool Attachment::isAttached() const noexcept
    {
        return impl_ != nullptr && impl_->attached && impl_->state != nullptr && impl_->state->open && !impl_->state->closing;
    }

    GameWIP::Status::Types::Status Attachment::backendsStatus(std::vector<Types::BackendInfo> &outBackends) const noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status ownerStatus = checkAttached(*impl_);
        if(!ownerStatus.ok())
        {
            return ownerStatus;
        }

        try
        {
            outBackends.assign(impl_->backendStatuses.begin(), impl_->backendStatuses.end());
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            return status(Code::OutOfMemory);
        }
    }

    Types::SurfaceId Attachment::surfaceId() const noexcept
    {
        return isAttached() ? Types::SurfaceId{surfaceValue(impl_->windowHandle)} : Types::SurfaceId{};
    }

    GameWIP::Status::Types::Result<bool> Attachment::handleMessage(std::uint32_t message, std::uint64_t wParam, std::int64_t lParam) noexcept
    {
        return handleMessage(message, wParam, lParam, surfaceId(), nullptr);
    }

    GameWIP::Status::Types::Result<bool> Attachment::handleMessage(
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        Types::SurfaceId surface) noexcept
    {
        return handleMessage(message, wParam, lParam, surface, nullptr);
    }

    GameWIP::Status::Types::Result<bool> Attachment::handleMessage(
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        Types::SurfaceId surface,
        void *windowHandle) noexcept
    {
        bool handled = false;
        const GameWIP::Status::Types::Status operationStatus = handleMessageStatus(message, wParam, lParam, surface, windowHandle, handled);
        if(!operationStatus.ok())
        {
            return GameWIP::Input::Internal::failedResult<bool>(operationStatus);
        }
        return GameWIP::Status::Types::Result<bool>::success(handled);
    }

    GameWIP::Status::Types::Result<void> Attachment::invalidateSurface(Types::SurfaceId surface) noexcept
    {
        if(impl_ == nullptr || !surface.isValid())
        {
            return GameWIP::Input::Internal::result(status(Code::InvalidArgument));
        }

        const GameWIP::Status::Types::Status ownerStatus = checkAttached(*impl_);
        if(!ownerStatus.ok())
        {
            return GameWIP::Input::Internal::result(ownerStatus);
        }

        const Types::SurfaceId previousSurface = impl_->state->activeSurface;
        impl_->state->activeSurface = surface;
        invalidateFocus(*impl_->state, *impl_, surface);
        impl_->state->activeSurface = previousSurface;
        return GameWIP::Status::Types::Result<void>::success();
    }

    GameWIP::Status::Types::Status Attachment::handleMessageStatus(
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        Types::SurfaceId surface,
        void *windowHandle,
        bool &outHandled) noexcept
    {
        outHandled = false;
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status ownerStatus = checkAttached(*impl_);
        if(!ownerStatus.ok())
        {
            return ownerStatus;
        }

        SystemState &state = *impl_->state;
        const Types::SurfaceId previousSurface = state.activeSurface;
        void *const previousWindowHandle = state.activeWindowHandle;
        state.activeSurface = surface;
        state.activeWindowHandle = windowHandle != nullptr ? windowHandle : impl_->windowHandle;
        if(message == WM_INPUT)
        {
            prepareRawInputPacket(state, *impl_, lParam);
        }
        GameWIP::Status::Types::Status firstFailure{};
        for(const Internal::Backends::Module &module : Internal::Backends::modules())
        {
            if(!module.platformAvailable || module.handleMessage == nullptr || !Internal::backendSelected(state.configuration, module.backend))
            {
                continue;
            }

            bool moduleHandled = false;
            const GameWIP::Status::Types::Status moduleStatus = module.handleMessage(state, impl_.get(), message, wParam, lParam, moduleHandled);
            outHandled = outHandled || moduleHandled;
            if(!moduleStatus.ok() && firstFailure.ok())
            {
                firstFailure = moduleStatus;
            }
        }
        impl_->rawInputPacketReady = false;

        if(message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && wParam == 0))
        {
            invalidateFocus(state, *impl_, surface);
            outHandled = true;
        }

        state.activeSurface = previousSurface;
        state.activeWindowHandle = previousWindowHandle;

        return firstFailure;
    }

    /// ------------------------------------------------------------
    /// Input session callbacks
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status Attachment::captureProvider(Internal::BackendWriter &writer, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr || attachment->system == nullptr)
        {
            return status(Code::NotOpen);
        }

        SystemState &state = *attachment->state;
        for(const Internal::Backends::Module &module : Internal::Backends::modules())
        {
            if(!module.platformAvailable || module.captureAttachment == nullptr || !Internal::backendSelected(state.configuration, module.backend))
            {
                continue;
            }

            const GameWIP::Status::Types::Status captureStatus = module.captureAttachment(state, writer, attachment);
            if(captureStatus.ok())
            {
                continue;
            }

            writer.markDiscontinuity();
            writer.recordBackendFailure(module.backend, captureStatus, "Backend attachment capture failed");
        }
        return {};
    }

    GameWIP::Status::Types::Status Attachment::stopProvider(void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return {};
        }

        // Preserve the provider and its context when native cleanup can be retried.
        const GameWIP::Status::Types::Status backendStatus = detachBackendModules(*attachment);
        if(!backendStatus.ok())
        {
            return backendStatus;
        }

        AttachmentState *owner = attachment;
        processAttachmentOwner.compare_exchange_strong(owner, nullptr, std::memory_order_acq_rel);

        // Clear attachment state.
        attachment->system = nullptr;
        resetAttachmentBackendStatuses(*attachment);
        attachment->state = nullptr;
        attachment->windowHandle = nullptr;
        attachment->attached = false;
        attachment->providerToken = 0;
        attachment->devices.clear();
        attachment->windowMessages.pendingHighSurrogate = 0;
        return {};
    }
} // namespace GameWIP::Input::Platform::Win32
