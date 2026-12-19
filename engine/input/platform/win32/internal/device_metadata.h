/// @file device_metadata.h
/// @brief Private Win32 device identity and descriptor queries.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

namespace GameWIP::Input::Platform::Win32
{
    struct HidDeviceStrings
    {
        std::string product;
        std::string manufacturer;
    };

    /// ------------------------------------------------------------
    /// Device identity and names
    /// ------------------------------------------------------------

    /// @brief Canonicalizes ASCII letters in a Windows device interface path.
    void canonicalizeDeviceInterfacePath(std::string &path) noexcept;

    [[nodiscard]] std::string rawDeviceName(HANDLE nativeDevice, std::wstring *outNativePath = nullptr);
    [[nodiscard]] std::string containerPersistentKey(std::wstring_view nativePath) noexcept;
    [[nodiscard]] HidDeviceStrings queryHidDeviceStrings(std::wstring_view nativePath) noexcept;
} // namespace GameWIP::Input::Platform::Win32
