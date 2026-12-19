/// @file discovery.cpp
/// @brief Exposes platform HID enumeration through the portable device API.

#include "hid/device.h"

#include "hid/device/platform/backend.h"

#include <vector>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Device discovery
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>> enumerateDevices() noexcept
    {
        return Platform::enumerateDevices();
    }
} // namespace GameWIP::HID
