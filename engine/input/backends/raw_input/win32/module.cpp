/// @file module.cpp
/// @brief Registers the Win32 Raw Input backend module.

#include "input/backends/backend.h"
#include "input/backends/raw_input/win32/backend_policy.h"
#include "input/backends/raw_input/win32/internal/devices.h"
#include "input/backends/raw_input/win32/internal/message.h"
#include "input/internal/provider_registry.h"
#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"

#include <algorithm>
#include <new>

#include <hidusage.h>
#include <dbt.h>

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_raw_input() noexcept;

namespace
{
    using GameWIP::Input::Internal::SystemState;
    using GameWIP::Input::Internal::Win32::AttachmentState;
    using GameWIP::Input::Types::BackendKind;
    using GameWIP::Input::Types::BackendStatus;
    using GameWIP::Status::Types::Code;
    using GameWIP::Status::Types::Status;

    [[nodiscard]] Status attachRawInput(SystemState &state, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return Status(Code::InvalidArgument);
        }

        const bool rawInputSelected = GameWIP::Input::Internal::backendSelected(state.configuration, BackendKind::Win32RawInput);
        attachment->rawInput.enabled = rawInputSelected;

        try
        {
            if(rawInputSelected)
            {
                Status registration = GameWIP::Input::Platform::Win32::registerRawInputCollection(
                    *attachment,
                    HID_USAGE_PAGE_GENERIC,
                    HID_USAGE_GENERIC_KEYBOARD,
                    RIDEV_DEVNOTIFY);
                if(registration.ok())
                {
                    registration = GameWIP::Input::Platform::Win32::registerRawInputCollection(
                        *attachment,
                        HID_USAGE_PAGE_GENERIC,
                        HID_USAGE_GENERIC_MOUSE,
                        RIDEV_DEVNOTIFY);
                }
                if(!registration.ok())
                {
                    const Status cleanup = GameWIP::Input::Platform::Win32::unregisterRawInput(*attachment);
                    if(!cleanup.ok())
                    {
                        registration = cleanup;
                    }
                    attachment->rawInput.enabled = false;
                    state.recordBackendFailure(BackendKind::Win32RawInput, std::nullopt, "Raw Input registration failed", registration);
                    GameWIP::Input::Platform::Win32::setBackendStatus(
                        *attachment,
                        BackendKind::Win32RawInput,
                        BackendStatus::Failed,
                        "Raw Input registration failed");
                }
                else
                {
                    GameWIP::Input::Platform::Win32::setBackendStatus(*attachment, BackendKind::Win32RawInput, BackendStatus::Enabled);
                }
            }

            const bool enumerated = attachment->rawInput.enabled ? GameWIP::Input::Platform::Win32::enumerateNativeDevices(state, *attachment) : true;
            if(!enumerated)
            {
                state.recordBackendFailure(
                    BackendKind::Win32RawInput,
                    std::nullopt,
                    "Raw Input device enumeration failed",
                    Status(Code::NativeFailure));
            }

            const auto hasCategory = [attachment](GameWIP::Input::Types::DeviceCategory category)
            {
                return std::any_of(
                    attachment->devices.begin(),
                    attachment->devices.end(),
                    [category](const GameWIP::Input::Platform::Win32::DeviceBinding &device)
                    {
                        return device.sourceBackend == BackendKind::Win32RawInput && GameWIP::Input::Types::hasCategory(device.categories, category);
                    });
            };

            if(attachment->rawInput.enabled && (!enumerated || !hasCategory(GameWIP::Input::Types::DeviceCategory::Keyboard)))
            {
                GameWIP::Input::Platform::Win32::addDevice(
                    state,
                    *attachment,
                    GameWIP::Input::Types::DeviceCategory::Keyboard,
                    0,
                    {},
                    {},
                    true,
                    GameWIP::Input::Types::SourceInfo{
                        .backend = BackendKind::Win32RawInput,
                        .backendName = "Win32 Raw Input",
                        .active = true,
                        .categories = GameWIP::Input::Types::DeviceCategory::Keyboard,
                    },
                    {},
                    GameWIP::Input::Types::IdentityConfidence::None,
                    GameWIP::Input::Types::DeviceOrigin::Physical,
                    GameWIP::Input::Types::DeviceCategory::Keyboard,
                    GameWIP::Input::Types::ValueProvenance::NativeDecoded);
            }
            if(attachment->rawInput.enabled && (!enumerated || !hasCategory(GameWIP::Input::Types::DeviceCategory::Mouse)))
            {
                GameWIP::Input::Platform::Win32::addDevice(
                    state,
                    *attachment,
                    GameWIP::Input::Types::DeviceCategory::Mouse,
                    0,
                    {},
                    {},
                    true,
                    GameWIP::Input::Types::SourceInfo{
                        .backend = BackendKind::Win32RawInput,
                        .backendName = "Win32 Raw Input",
                        .active = true,
                        .categories = GameWIP::Input::Types::DeviceCategory::Mouse,
                    },
                    {},
                    GameWIP::Input::Types::IdentityConfidence::None,
                    GameWIP::Input::Types::DeviceOrigin::Physical,
                    GameWIP::Input::Types::DeviceCategory::Mouse,
                    GameWIP::Input::Types::ValueProvenance::NativeDecoded);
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

    [[nodiscard]] Status detachRawInput(SystemState &, void *context) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return {};
        }

        const Status unregisterStatus = GameWIP::Input::Platform::Win32::unregisterRawInput(*attachment);
        if(!unregisterStatus.ok())
        {
            return unregisterStatus;
        }
        attachment->rawInput.enabled = false;
        return {};
    }

    [[nodiscard]] Status handleRawInputModuleMessage(
        SystemState &state,
        void *context,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept
    {
        auto *attachment = static_cast<AttachmentState *>(context);
        if(attachment == nullptr)
        {
            return Status(Code::InvalidArgument);
        }

        if(message == WM_INPUT)
        {
            if(attachment->rawInput.enabled)
            {
                return GameWIP::Input::Platform::Win32::handleRawInputMessage(state, *attachment, message, wParam, lParam, outHandled);
            }
            return {};
        }

        const bool rawInputEnabled = attachment->rawInput.enabled;
        if(message == WM_DEVICECHANGE)
        {
            const bool deviceChange = wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE || wParam == DBT_DEVNODES_CHANGED;
            if(!deviceChange || !rawInputEnabled)
            {
                return {};
            }

            if(!GameWIP::Input::Platform::Win32::enumerateNativeDevices(state, *attachment))
            {
                state.recordBackendFailure(
                    BackendKind::Win32RawInput,
                    std::nullopt,
                    "Raw Input device enumeration failed after device change",
                    Status(Code::NativeFailure));
            }
            outHandled = true;
            return {};
        }

        if(message != WM_INPUT_DEVICE_CHANGE || !rawInputEnabled)
        {
            return {};
        }

        if(wParam == GIDC_ARRIVAL)
        {
            if(!GameWIP::Input::Platform::Win32::enumerateNativeDevices(state, *attachment))
            {
                state.recordBackendFailure(
                    BackendKind::Win32RawInput,
                    std::nullopt,
                    "Raw Input device enumeration failed after arrival",
                    Status(Code::NativeFailure));
            }
        }
        else if(wParam == GIDC_REMOVAL)
        {
            void *nativeDevice = reinterpret_cast<void *>(static_cast<std::uintptr_t>(lParam));
            for(const auto category : {GameWIP::Input::Types::DeviceCategory::Keyboard, GameWIP::Input::Types::DeviceCategory::Mouse})
            {
                if(auto *device = GameWIP::Input::Platform::Win32::findNativeDevice(*attachment, BackendKind::Win32RawInput, nativeDevice);
                   device != nullptr && GameWIP::Input::Types::hasCategory(device->categories, category))
                {
                    GameWIP::Input::Platform::Win32::invalidateDevice(state, *attachment, *device, GameWIP::Input::Types::EventCause::Disconnected);
                }
            }
        }
        outHandled = true;
        return {};
    }
} // namespace

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_raw_input() noexcept
{
    return {
        .backend = GameWIP::Input::Types::BackendKind::Win32RawInput,
        .priorities = GameWIP::Input::Internal::Backends::RawInput::Win32::kPriorities,
        .platformAvailable = true,
        .requiresAttachment = true,
        .attach = &attachRawInput,
        .handleMessage = &handleRawInputModuleMessage,
        .detach = &detachRawInput,
    };
}
