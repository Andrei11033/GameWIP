/// @file discovery.cpp
/// @brief Exposes platform HID enumeration through the portable device API.

#include "hid/device.h"

#include "hid/device/internal/profiling.h"
#include "hid/device/platform/backend.h"

#include <vector>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Device discovery
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::vector<DeviceInfo>> enumerateDevices() noexcept
    {
        GAMEWIP_HID_DEVICE_PROFILE_ZONE("HID Device Enumeration API");
        return Platform::enumerateDevices();
    }
} // namespace GameWIP::HID
