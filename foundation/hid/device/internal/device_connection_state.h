/// @file device_connection_state.h
/// @brief Private shared state for synchronous HID I/O and bounded requests.
#pragma once

#include "hid/device.h"
#include "hid/device/platform/backend.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace GameWIP::HID::Internal
{
    /// ------------------------------------------------------------
    /// Feature-report records
    /// ------------------------------------------------------------

    struct FeatureReportRequest
    {
        // Queued request
        std::uint64_t id = 0;
        std::vector<std::byte> bytes{};
        bool write = false;
    };

    struct FeatureReportResult
    {
        // Completed request
        std::uint64_t id = 0;
        GameWIP::Status::Types::Status status{};
        std::vector<std::byte> bytes{};
        bool write = false;
    };

    /// ------------------------------------------------------------
    /// Connection state
    /// ------------------------------------------------------------

    class DeviceConnectionState final
    {
    public:
        ~DeviceConnectionState();

        // Open device
        Types::DeviceConfiguration configuration{};
        Types::DeviceInfo info{};
        Types::Descriptor descriptor{};
        std::unique_ptr<Platform::NativeConnection> native{};

        // Feature-report queue
        std::vector<FeatureReportRequest> requests{};
        std::vector<FeatureReportResult> completions{};

        // Worker synchronization
        std::mutex mutex{};
        std::timed_mutex ioMutex{};
        std::condition_variable_any condition{};
        std::jthread worker{};

        // Connection state
        std::uint64_t nextRequestId = 1;
        std::size_t outstandingRequests = 0;
        bool hasInputReports = false;
        bool opened = false;
    };
} // namespace GameWIP::HID::Internal
