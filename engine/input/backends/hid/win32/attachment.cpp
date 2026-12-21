/// @file attachment.cpp
/// @brief Owns the Win32 attachment route for Raw Input HID reports.

#include "input/backends/hid/win32/internal/provider.h"

#include "input/internal/provider_registry.h"
#include "input/internal/system_state.h"
#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/platform/win32/internal/device_metadata.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <dbt.h>
#include <hidusage.h>

namespace GameWIP::Input::Platform::Win32
{
    namespace
    {
        using GameWIP::Input::Internal::Backends::Hid::Win32::HidAttachmentState;
        using GameWIP::Input::Internal::Backends::Hid::Win32::RawInputDevice;
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        constexpr GUID kHidInterfaceGuid{
            0x4D1E55B2,
            0xF16F,
            0x11CF,
            {0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30},
        };

        [[nodiscard]] Status registerCollection(HidAttachmentState &attachment, USHORT usagePage, USHORT usage) noexcept
        {
            const std::pair<USHORT, USHORT> collection{usagePage, usage};
            if(std::ranges::find(attachment.registeredCollections, collection) != attachment.registeredCollections.end())
            {
                return {};
            }

            try
            {
                attachment.registeredCollections.push_back(collection);
            }
            catch(const std::bad_alloc &)
            {
                return Status(Code::OutOfMemory);
            }
            catch(...)
            {
                return Status(Code::SizeLimitExceeded);
            }

            RAWINPUTDEVICE device{
                .usUsagePage = usagePage,
                .usUsage = usage,
                .dwFlags = static_cast<DWORD>(RIDEV_DEVNOTIFY | (usage == 0 ? RIDEV_PAGEONLY : 0)),
                .hwndTarget = attachment.windowHandle,
            };
            if(!RegisterRawInputDevices(&device, 1, sizeof(device)))
            {
                const DWORD error = GetLastError();
                attachment.registeredCollections.pop_back();
                return nativeStatus(error);
            }

            return {};
        }

        [[nodiscard]] Status describeRawInputDevice(HANDLE nativeDevice, RawInputDevice &outDevice) noexcept
        {
            try
            {
                RID_DEVICE_INFO nativeInfo{};
                nativeInfo.cbSize = sizeof(nativeInfo);
                UINT nativeInfoSize = sizeof(nativeInfo);
                if(GetRawInputDeviceInfoW(nativeDevice, RIDI_DEVICEINFO, &nativeInfo, &nativeInfoSize) == static_cast<UINT>(-1))
                {
                    return nativeStatus(GetLastError());
                }
                if(nativeInfo.dwType != RIM_TYPEHID)
                {
                    return Status(Code::InvalidArgument);
                }

                std::wstring nativePath;
                std::string path = rawDeviceName(nativeDevice, &nativePath);
                if(path.empty())
                {
                    return Status(Code::NotFound);
                }

                outDevice.nativeDevice = nativeDevice;
                outDevice.info = {
                    .path = std::move(path),
                    .usagePage = nativeInfo.hid.usUsagePage,
                    .usage = nativeInfo.hid.usUsage,
                    .vendorId = static_cast<std::uint16_t>(nativeInfo.hid.dwVendorId),
                    .productId = static_cast<std::uint16_t>(nativeInfo.hid.dwProductId),
                    .version = static_cast<std::uint16_t>(nativeInfo.hid.dwVersionNumber),
                    .accessible = false,
                };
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

        [[nodiscard]] RawInputDevice *findRawInputDevice(HidAttachmentState &attachment, HANDLE nativeDevice) noexcept
        {
            const auto device = std::find_if(
                attachment.devices.begin(),
                attachment.devices.end(),
                [nativeDevice](const RawInputDevice &candidate)
                {
                    return candidate.nativeDevice == nativeDevice;
                });
            return device == attachment.devices.end() ? nullptr : &*device;
        }

        [[nodiscard]] Status useDiscoveredMetadata(HidAttachmentState &attachment, RawInputDevice &device) noexcept
        {
            if(attachment.provider == nullptr)
            {
                return {};
            }

            const auto discovered = std::find_if(
                attachment.provider->discoveredDevices.begin(),
                attachment.provider->discoveredDevices.end(),
                [&device](const GameWIP::HID::Types::DeviceInfo &candidate)
                {
                    return candidate.path == device.info.path;
                });
            if(discovered != attachment.provider->discoveredDevices.end())
            {
                try
                {
                    device.info = *discovered;
                }
                catch(const std::bad_alloc &)
                {
                    return Status(Code::OutOfMemory);
                }
            }
            return {};
        }

        [[nodiscard]] Status cacheRawInputDevice(HidAttachmentState &attachment, RawInputDevice &&device) noexcept
        {
            try
            {
                RawInputDevice *existing = findRawInputDevice(attachment, device.nativeDevice);
                if(existing == nullptr)
                {
                    const auto samePath = std::find_if(
                        attachment.devices.begin(),
                        attachment.devices.end(),
                        [&device](const RawInputDevice &candidate)
                        {
                            return candidate.info.path == device.info.path;
                        });
                    existing = samePath == attachment.devices.end() ? nullptr : &*samePath;
                }

                if(existing == nullptr)
                {
                    attachment.devices.push_back(std::move(device));
                    return {};
                }

                existing->nativeDevice = device.nativeDevice;
                existing->info = std::move(device.info);
                existing->seenGeneration = attachment.enumerationGeneration;
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return Status(Code::OutOfMemory);
            }
        }

        [[nodiscard]] Status enumerateRawInputHidDevices(SystemState &state, AttachmentState &attachment) noexcept
        {
            HidAttachmentState &hid = attachment.hid;
            if(!hid.enabled)
            {
                return {};
            }

            UINT deviceCount = 0;
            if(GetRawInputDeviceList(nullptr, &deviceCount, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1))
            {
                return nativeStatus(GetLastError());
            }
            try
            {
                std::vector<RAWINPUTDEVICELIST> nativeDevices(static_cast<std::size_t>(deviceCount));
                UINT received = deviceCount;
                if(deviceCount != 0 && GetRawInputDeviceList(nativeDevices.data(), &received, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1))
                {
                    return nativeStatus(GetLastError());
                }
                if(received > nativeDevices.size())
                {
                    return Status(Code::InvalidData);
                }

                if(++hid.enumerationGeneration == 0)
                {
                    for(RawInputDevice &device : hid.devices)
                    {
                        device.seenGeneration = 0;
                    }
                    hid.enumerationGeneration = 1;
                }

                for(std::size_t index = 0; index < static_cast<std::size_t>(received); ++index)
                {
                    const RAWINPUTDEVICELIST &nativeDevice = nativeDevices[index];
                    if(nativeDevice.dwType != RIM_TYPEHID)
                    {
                        continue;
                    }

                    RawInputDevice device{};
                    const Status descriptionStatus = describeRawInputDevice(nativeDevice.hDevice, device);
                    if(!descriptionStatus.ok())
                    {
                        if(descriptionStatus.code() != Code::NotFound && descriptionStatus.code() != Code::InvalidArgument)
                        {
                            state.recordBackendFailure(
                                Types::BackendKind::Win32Hid,
                                std::nullopt,
                                "Failed to inspect a Raw Input HID interface",
                                descriptionStatus);
                        }
                        continue;
                    }

                    // Reuse the asynchronous HID monitor's richer metadata when it has reached this interface.
                    const Status metadataStatus = useDiscoveredMetadata(hid, device);
                    if(!metadataStatus.ok())
                    {
                        return metadataStatus;
                    }
                    device.seenGeneration = hid.enumerationGeneration;

                    const Status registrationStatus = registerCollection(hid, device.info.usagePage, device.info.usage);
                    if(!registrationStatus.ok())
                    {
                        state.recordBackendFailure(
                            Types::BackendKind::Win32Hid,
                            std::nullopt,
                            "Failed to register a Raw Input HID collection",
                            registrationStatus);
                        continue;
                    }

                    const Status cacheStatus = cacheRawInputDevice(hid, std::move(device));
                    if(!cacheStatus.ok())
                    {
                        if(cacheStatus.code() == Code::OutOfMemory)
                        {
                            return cacheStatus;
                        }
                        state.recordBackendFailure(
                            Types::BackendKind::Win32Hid,
                            std::nullopt,
                            "Raw Input HID device cache could not be updated",
                            cacheStatus);
                    }
                }

                for(RawInputDevice &device : hid.devices)
                {
                    if(device.nativeDevice == nullptr || device.seenGeneration == hid.enumerationGeneration)
                    {
                        continue;
                    }

                    disconnectRawInputHidDevice(state, *hid.provider, device.info.path);
                    device.nativeDevice = nullptr;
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

        [[nodiscard]] Status resolveRawInputHidDevice(
            SystemState &state,
            AttachmentState &attachment,
            HANDLE nativeDevice,
            RawInputDevice *&outDevice) noexcept
        {
            outDevice = findRawInputDevice(attachment.hid, nativeDevice);
            if(outDevice != nullptr)
            {
                return useDiscoveredMetadata(attachment.hid, *outDevice);
            }

            RawInputDevice device{};
            const Status descriptionStatus = describeRawInputDevice(nativeDevice, device);
            if(!descriptionStatus.ok())
            {
                return descriptionStatus;
            }
            const Status metadataStatus = useDiscoveredMetadata(attachment.hid, device);
            if(!metadataStatus.ok())
            {
                return metadataStatus;
            }

            const Status registrationStatus = registerCollection(attachment.hid, device.info.usagePage, device.info.usage);
            if(!registrationStatus.ok())
            {
                return registrationStatus;
            }

            const Status cacheStatus = cacheRawInputDevice(attachment.hid, std::move(device));
            if(!cacheStatus.ok())
            {
                return cacheStatus;
            }
            outDevice = findRawInputDevice(attachment.hid, nativeDevice);
            if(outDevice == nullptr)
            {
                state.recordBackendFailure(
                    Types::BackendKind::Win32Hid,
                    std::nullopt,
                    "Raw Input HID interface could not be cached",
                    Status(Code::NotFound));
                return Status(Code::NotFound);
            }
            return {};
        }

        [[nodiscard]] bool isStaleRawInputHandle(const Status &status) noexcept
        {
            const GameWIP::Status::Types::Diagnostic *diagnostic = status.diagnostic();
            if(diagnostic == nullptr || !diagnostic->nativeCode.has_value() ||
               diagnostic->nativeCode->domain != GameWIP::Status::Types::NativeCodeDomain::Win32Error)
            {
                return false;
            }

            return diagnostic->nativeCode->value == ERROR_INVALID_HANDLE || diagnostic->nativeCode->value == ERROR_DEVICE_NOT_CONNECTED;
        }

        [[nodiscard]] Status unregisterCollections(HidAttachmentState &attachment) noexcept
        {
            Status firstFailure{};
            for(std::size_t index = 0; index < attachment.registeredCollections.size();)
            {
                const auto [usagePage, usage] = attachment.registeredCollections[index];
                RAWINPUTDEVICE device{
                    .usUsagePage = usagePage,
                    .usUsage = usage,
                    .dwFlags = RIDEV_REMOVE,
                    .hwndTarget = nullptr,
                };
                if(!RegisterRawInputDevices(&device, 1, sizeof(device)))
                {
                    if(firstFailure.ok())
                    {
                        firstFailure = nativeStatus(GetLastError());
                    }
                    ++index;
                    continue;
                }

                attachment.registeredCollections.erase(attachment.registeredCollections.begin() + static_cast<std::ptrdiff_t>(index));
            }
            return firstFailure;
        }

        void disconnectRawInputHidHandle(SystemState &state, AttachmentState &attachment, HANDLE nativeDevice) noexcept
        {
            RawInputDevice *device = findRawInputDevice(attachment.hid, nativeDevice);
            if(device == nullptr)
            {
                return;
            }

            if(attachment.hid.provider != nullptr)
            {
                disconnectRawInputHidDevice(state, *attachment.hid.provider, device->info.path);
            }
            device->nativeDevice = nullptr;
        }

        void recordHidAttachmentFailure(SystemState &state, const Status &failure, std::string_view context) noexcept
        {
            if(!failure.ok())
            {
                state.recordBackendFailure(Types::BackendKind::Win32Hid, std::nullopt, context, failure);
            }
        }
    } // namespace

    Status attachHidAttachment(Internal::SystemState &state, Internal::Win32::AttachmentState &attachment) noexcept
    {
        HidAttachmentState &hid = attachment.hid;
        hid.enabled = false;
        hid.provider = nullptr;
        hid.windowHandle = reinterpret_cast<HWND>(attachment.windowHandle);

        if(!Internal::backendSelected(state.configuration, Types::BackendKind::Win32Hid))
        {
            return {};
        }

        const auto provider = std::find_if(
            state.providers.begin(),
            state.providers.end(),
            [](const Internal::ProviderRegistration &candidate)
            {
                return candidate.hooks.backend == Types::BackendKind::Win32Hid;
            });
        if(provider == state.providers.end() || provider->hooks.context == nullptr)
        {
            return Status(Code::NotFound);
        }

        auto *hidProvider = static_cast<HidSystemProviderState *>(provider->hooks.context);
        hid.provider = &hidProvider->hid;
        hid.enabled = true;

        DEV_BROADCAST_DEVICEINTERFACE_W filter{};
        filter.dbcc_size = sizeof(filter);
        filter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
        filter.dbcc_classguid = kHidInterfaceGuid;
        hid.deviceNotification = RegisterDeviceNotificationW(reinterpret_cast<HWND>(attachment.windowHandle), &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
        if(hid.deviceNotification == nullptr)
        {
            const Status registrationStatus = nativeStatus(GetLastError());
            hid.enabled = false;
            hid.provider = nullptr;
            return registrationStatus;
        }

        const Status enumerationStatus = enumerateRawInputHidDevices(state, attachment);
        if(!enumerationStatus.ok())
        {
            (void)UnregisterDeviceNotification(hid.deviceNotification);
            hid.deviceNotification = nullptr;
            const Status cleanupStatus = unregisterCollections(hid);
            hid.enabled = false;
            hid.provider = nullptr;
            return cleanupStatus.ok() ? enumerationStatus : cleanupStatus;
        }

        return {};
    }

    Status handleHidAttachmentMessage(
        Internal::SystemState &state,
        Internal::Win32::AttachmentState &attachment,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept
    {
        outHandled = false;
        HidAttachmentState &hid = attachment.hid;
        if(!hid.enabled || hid.provider == nullptr)
        {
            return {};
        }

        if(message == WM_INPUT)
        {
            if(!attachment.rawInputPacketReady)
            {
                return {};
            }

            const std::size_t received = attachment.rawInputPacketSize;
            const RAWINPUT &raw = attachment.rawInputData.front();
            if(raw.header.dwType != RIM_TYPEHID)
            {
                return {};
            }
            outHandled = true;

            constexpr std::size_t reportDataOffset = offsetof(RAWINPUT, data.hid.bRawData);
            if(received < reportDataOffset)
            {
                state.recordInvalidReport(
                    Code::InvalidData,
                    "The Raw Input HID packet is shorter than its report header.",
                    Types::BackendKind::Win32Hid);
                return {};
            }

            RawInputDevice *device = nullptr;
            const Status resolutionStatus = resolveRawInputHidDevice(state, attachment, raw.header.hDevice, device);
            if(!resolutionStatus.ok() || device == nullptr)
            {
                if(resolutionStatus.code() == Code::OutOfMemory)
                {
                    return resolutionStatus;
                }
                if(isStaleRawInputHandle(resolutionStatus))
                {
                    Internal::BackendWriter{state}.recordDroppedObservations();
                }
                else
                {
                    state.recordInvalidReport(
                        resolutionStatus,
                        "The Raw Input HID handle has no usable interface metadata.",
                        Types::BackendKind::Win32Hid);
                }
                return {};
            }

            const std::size_t reportSize = raw.data.hid.dwSizeHid;
            const std::size_t reportCount = raw.data.hid.dwCount;
            const std::size_t reportBytes = received - reportDataOffset;
            if(reportSize == 0 || reportCount > reportBytes / reportSize)
            {
                state.recordInvalidReport(
                    Code::InvalidData,
                    "The Raw Input HID report count or size exceeds its packet.",
                    Types::BackendKind::Win32Hid);
                return {};
            }

            const std::span<const std::byte> packet{attachment.rawInputPacket};
            const std::span<const std::byte> receivedPacket = packet.first(received);
            for(std::size_t index = 0; index < reportCount; ++index)
            {
                const std::span<const std::byte> report = receivedPacket.subspan(reportDataOffset + index * reportSize, reportSize);
                const Status reportStatus = processRawInputHidReport(state, *hid.provider, device->info, report);
                if(reportStatus.ok())
                {
                    continue;
                }
                recordHidAttachmentFailure(state, reportStatus, "Raw Input HID report processing failed");
                if(reportStatus.code() == Code::OutOfMemory)
                {
                    return reportStatus;
                }
            }
            return {};
        }

        if(message == WM_INPUT_DEVICE_CHANGE)
        {
            if(wParam == GIDC_ARRIVAL)
            {
                recordHidAttachmentFailure(
                    state,
                    enumerateRawInputHidDevices(state, attachment),
                    "HID Raw Input enumeration failed after device arrival");
            }
            else if(wParam == GIDC_REMOVAL)
            {
                disconnectRawInputHidHandle(state, attachment, reinterpret_cast<HANDLE>(static_cast<std::uintptr_t>(lParam)));
            }
            outHandled = true;
            return {};
        }

        if(message == WM_DEVICECHANGE && (wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE || wParam == DBT_DEVNODES_CHANGED))
        {
            recordHidAttachmentFailure(state, enumerateRawInputHidDevices(state, attachment), "HID Raw Input enumeration failed after device change");
            outHandled = true;
        }
        return {};
    }

    Status detachHidAttachment(Internal::SystemState &state, Internal::Win32::AttachmentState &attachment) noexcept
    {
        HidAttachmentState &hid = attachment.hid;
        const Status unregisterStatus = unregisterCollections(hid);
        if(!unregisterStatus.ok())
        {
            return unregisterStatus;
        }

        if(hid.deviceNotification != nullptr && !UnregisterDeviceNotification(hid.deviceNotification))
        {
            return nativeStatus(GetLastError());
        }
        hid.deviceNotification = nullptr;

        if(hid.provider != nullptr)
        {
            detachRawInputHidDevices(state, *hid.provider);
        }
        hid.enabled = false;
        hid.provider = nullptr;
        hid.enumerationGeneration = 0;
        std::vector<std::pair<USHORT, USHORT>>{}.swap(hid.registeredCollections);
        std::vector<RawInputDevice>{}.swap(hid.devices);
        return {};
    }
} // namespace GameWIP::Input::Platform::Win32
