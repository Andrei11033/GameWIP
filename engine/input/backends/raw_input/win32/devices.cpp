/// @file devices.cpp
/// @brief Win32 Raw Input device discovery and cleanup.

#include "input/backends/raw_input/win32/internal/devices.h"
#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/platform/win32/internal/device_metadata.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace GameWIP::Input::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Native input registration
    /// ------------------------------------------------------------

    [[nodiscard]] GameWIP::Status::Types::Status registerRawInputCollection(AttachmentState &attachment, USHORT usagePage, USHORT usage, DWORD flags)
    {
        const auto registeredCollections = std::span{attachment.rawInput.registeredCollections}.first(attachment.rawInput.registeredCollectionCount);
        const auto registered = std::ranges::find(registeredCollections, std::pair<USHORT, USHORT>{usagePage, usage});
        if(registered != registeredCollections.end())
        {
            return GameWIP::Status::Types::Status{};
        }

        if(attachment.rawInput.registeredCollectionCount >= attachment.rawInput.registeredCollections.size())
        {
            return status(Code::SizeLimitExceeded);
        }

        RAWINPUTDEVICE device{
            .usUsagePage = usagePage,
            .usUsage = usage,
            .dwFlags = flags,
            .hwndTarget = reinterpret_cast<HWND>(attachment.windowHandle),
        };
        if(!RegisterRawInputDevices(&device, 1, sizeof(device)))
        {
            return nativeStatus(GetLastError());
        }

        attachment.rawInput.registeredCollections[attachment.rawInput.registeredCollectionCount] = {usagePage, usage};
        ++attachment.rawInput.registeredCollectionCount;
        return GameWIP::Status::Types::Status{};
    }

    /// ------------------------------------------------------------
    /// Raw Input device discovery
    /// ------------------------------------------------------------

    [[nodiscard]] bool addRawDevice(SystemState &state, AttachmentState &attachment, Types::DeviceCategory category, HANDLE nativeDevice)
    {
        if(nativeDevice == nullptr)
        {
            return false;
        }

        if(DeviceBinding *existing = findNativeDevice(attachment, Types::BackendKind::Win32RawInput, nativeDevice); existing != nullptr)
        {
            reconnectDevice(state, attachment, *existing);
            return true;
        }
        const std::uint32_t slot = static_cast<std::uint32_t>(attachment.devices.size() + 1);
        std::wstring nativePath;
        const std::string path = rawDeviceName(nativeDevice, &nativePath);
        const std::string pathKey = path.empty() ? std::string{} : "win32:device:path:" + path;

        // Rebind a known source when Windows assigns it a new native handle.
        if(!pathKey.empty())
        {
            const auto existingSource = std::find_if(
                attachment.devices.begin(),
                attachment.devices.end(),
                [category, &pathKey](const DeviceBinding &candidate)
                {
                    return Types::hasCategory(candidate.categories, category) && candidate.sourceBackend == Types::BackendKind::Win32RawInput &&
                           candidate.sourcePersistentKey == pathKey;
                });
            if(existingSource != attachment.devices.end())
            {
                existingSource->nativeDevice = nativeDevice;
                reconnectDevice(state, attachment, *existingSource);
                return true;
            }
        }

        const std::string containerKey = containerPersistentKey(nativePath);
        const std::string logicalKey = containerKey.empty() ? pathKey : containerKey;
        const Types::IdentityConfidence logicalConfidence =
            pathKey.empty() ? Types::IdentityConfidence::None
                            : (containerKey.empty() ? Types::IdentityConfidence::ConnectionPath : Types::IdentityConfidence::DeviceUnique);
        const HidDeviceStrings deviceStrings = queryHidDeviceStrings(nativePath);
        const std::string &displayName = deviceStrings.product;

        addDevice(
            state,
            attachment,
            category,
            slot,
            displayName,
            deviceStrings.manufacturer,
            true,
            Types::SourceInfo{
                .backend = Types::BackendKind::Win32RawInput,
                .backendName = "Win32 Raw Input",
                .active = true,
                .persistentKey = pathKey,
                .identityConfidence = pathKey.empty() ? Types::IdentityConfidence::None : Types::IdentityConfidence::ConnectionPath,
            },
            logicalKey,
            logicalConfidence,
            Types::DeviceOrigin::Physical,
            category,
            Types::ValueProvenance::NativeDecoded);
        DeviceBinding &binding = attachment.devices.back();
        binding.nativeDevice = nativeDevice;
        return true;
    }

    [[nodiscard]] DeviceBinding *resolveRawDevice(
        SystemState &state,
        AttachmentState &attachment,
        Types::DeviceCategory category,
        HANDLE nativeDevice)
    {
        if(category != Types::DeviceCategory::Keyboard && category != Types::DeviceCategory::Mouse)
        {
            return nullptr;
        }

        // Register handles before routing their reports.
        if(nativeDevice != nullptr)
        {
            if(DeviceBinding *existing = findNativeDevice(attachment, Types::BackendKind::Win32RawInput, nativeDevice); existing != nullptr)
            {
                reconnectDevice(state, attachment, *existing);
                return existing;
            }

            if(!addRawDevice(state, attachment, category, nativeDevice))
            {
                return nullptr;
            }
            return findNativeDevice(attachment, Types::BackendKind::Win32RawInput, nativeDevice);
        }

        // Keep anonymous reports separate from enumerated physical devices.
        if(DeviceBinding *fallback = findDevice(attachment, Types::BackendKind::Win32RawInput, category, 0); fallback != nullptr)
        {
            return fallback;
        }

        addDevice(
            state,
            attachment,
            category,
            0,
            {},
            {},
            true,
            Types::SourceInfo{
                .backend = Types::BackendKind::Win32RawInput,
                .backendName = "Win32 Raw Input",
                .active = true,
                .categories = category,
            },
            {},
            Types::IdentityConfidence::None,
            Types::DeviceOrigin::Physical,
            category,
            Types::ValueProvenance::NativeDecoded);
        return findDevice(attachment, Types::BackendKind::Win32RawInput, category, 0);
    }

    [[nodiscard]] bool enumerateNativeDevices(SystemState &state, AttachmentState &attachment)
    {
        UINT deviceCount = 0;
        if(GetRawInputDeviceList(nullptr, &deviceCount, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1))
        {
            return false;
        }

        if(deviceCount == 0)
        {
            return true;
        }
        std::vector<RAWINPUTDEVICELIST> devices(static_cast<std::size_t>(deviceCount));
        UINT received = deviceCount;
        if(GetRawInputDeviceList(devices.data(), &received, sizeof(RAWINPUTDEVICELIST)) == static_cast<UINT>(-1))
        {
            return false;
        }

        for(std::size_t index = 0; index < static_cast<std::size_t>(received); ++index)
        {
            const RAWINPUTDEVICELIST &device = devices[index];
            if(device.dwType == RIM_TYPEKEYBOARD)
            {
                if(attachment.rawInput.enabled)
                {
                    (void)addRawDevice(state, attachment, Types::DeviceCategory::Keyboard, device.hDevice);
                }
                continue;
            }

            if(device.dwType == RIM_TYPEMOUSE)
            {
                if(attachment.rawInput.enabled)
                {
                    (void)addRawDevice(state, attachment, Types::DeviceCategory::Mouse, device.hDevice);
                }
                continue;
            }
        }
        return true;
    }

    /// ------------------------------------------------------------
    /// Input registration cleanup
    /// ------------------------------------------------------------

    [[nodiscard]] GameWIP::Status::Types::Status unregisterRawInput(AttachmentState &attachment) noexcept
    {
        GameWIP::Status::Types::Status firstFailure{};

        for(std::size_t index = 0; index < attachment.rawInput.registeredCollectionCount;)
        {
            const auto [usagePage, usage] = attachment.rawInput.registeredCollections[index];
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

            for(std::size_t moveIndex = index + 1; moveIndex < attachment.rawInput.registeredCollectionCount; ++moveIndex)
            {
                attachment.rawInput.registeredCollections[moveIndex - 1] = attachment.rawInput.registeredCollections[moveIndex];
            }
            --attachment.rawInput.registeredCollectionCount;
        }

        return firstFailure;
    }
} // namespace GameWIP::Input::Platform::Win32
