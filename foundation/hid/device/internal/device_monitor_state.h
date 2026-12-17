/// @file device_monitor_state.h
/// @brief Private worker state for asynchronous HID discovery.
#pragma once

#include "hid/device.h"
#include "hid/device/platform/backend.h"

#include <mutex>
#include <thread>
#include <vector>

namespace GameWIP::HID::Internal
{
    /// @brief Owns one bounded snapshot slot and its discovery worker.
    class DeviceMonitorState final
    {
    public:
        ~DeviceMonitorState()
        {
            worker.request_stop();
        }

        // Worker synchronization and published result
        mutable std::mutex mutex{};
        std::vector<Types::DeviceInfo> snapshot{};
        GameWIP::Status::Types::Status failure{};
        std::jthread worker{};

        // Monitor state
        bool snapshotReady = false;
        bool failureReady = false;
        bool open = false;
    };
} // namespace GameWIP::HID::Internal
