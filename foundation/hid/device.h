/// @file device.h
/// @brief Cross-platform HID device discovery and transport.
#pragma once

#include "hid/types.h"
#include "status/result.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace GameWIP::HID
{
    namespace Internal
    {
        class DeviceConnectionState;
    } // namespace Internal

    /// ------------------------------------------------------------
    /// Device metadata
    /// ------------------------------------------------------------

    /// @brief Metadata available for one enumerated HID interface.
    struct DeviceInfo
    {
        // Device identity
        std::string path{};         ///< Platform device path encoded as UTF-8.
        std::string name{};         ///< Product name when available.
        std::string manufacturer{}; ///< Manufacturer name when available.
        std::string serialNumber{}; ///< Serial number when available.

        // HID identity
        std::uint16_t usagePage = 0; ///< Top-level collection usage page when available.
        std::uint16_t usage = 0;     ///< Top-level collection usage when available.
        std::uint16_t vendorId = 0;  ///< Vendor ID, or zero when unavailable.
        std::uint16_t productId = 0; ///< Product ID, or zero when unavailable.
        std::uint16_t version = 0;   ///< Device version, or zero when unavailable.

        // Transport access
        std::uint32_t bus = 0;   ///< Backend bus identifier when available.
        bool accessible = false; ///< Whether the current user can open the interface.
    };

    /// ------------------------------------------------------------
    /// Feature-report requests
    /// ------------------------------------------------------------

    /// @brief Bounds for queued Feature-report reads.
    struct DeviceConfiguration
    {
        std::size_t maximumPendingFeatureRequests = 8; ///< Maximum queued, active, and completed requests.
        std::size_t maximumFeatureReportBytes = 4096;  ///< Maximum bytes retained for one report.
    };

    /// @brief Result of an asynchronously completed Feature-report read.
    struct FeatureReportCompletion
    {
        std::uint64_t requestId = 0;                      ///< Request token returned by requestFeatureReport.
        GameWIP::Status::Types::Status operationStatus{}; ///< Device operation status; may be a failure.
        std::size_t bytesWritten = 0;                     ///< Bytes copied to the caller's destination.
    };

    /// ------------------------------------------------------------
    /// Device connection
    /// ------------------------------------------------------------

    /// @brief Open HID interface with checked report I/O.
    /// @note Serialize calls on one connection, including open and close.
    class DeviceConnection final
    {
    public:
        // Connection lifetime
        DeviceConnection() noexcept;
        ~DeviceConnection();

        DeviceConnection(const DeviceConnection &) = delete;
        DeviceConnection &operator=(const DeviceConnection &) = delete;

        /// @brief Transfers the open connection and its queued Feature requests.
        DeviceConnection(DeviceConnection &&) noexcept;

        /// @brief Closes this connection, then takes the other connection.
        DeviceConnection &operator=(DeviceConnection &&) noexcept;

        // Connection state
        /// @brief Opens the interface identified by its enumerated UTF-8 path.
        [[nodiscard]] GameWIP::Status::Types::Result<void> open(const DeviceInfo &device, DeviceConfiguration configuration = {}) noexcept;

        /// @brief Closes the interface and cancels pending Feature requests.
        void close() noexcept;

        /// @brief Reports whether an interface is open.
        [[nodiscard]] bool isOpen() const noexcept;

        /// @brief Returns the opened device's metadata while connected.
        [[nodiscard]] const DeviceInfo *info() const noexcept;

        /// @brief Returns the portable report layout while connected.
        [[nodiscard]] const Types::Descriptor *descriptor() const noexcept;

        // Input and Output reports
        /// @brief Reads one Input report into caller storage.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> readInput(
            std::span<std::byte> destination,
            std::chrono::milliseconds timeout) noexcept;

        /// @brief Writes one Output report.
        [[nodiscard]] GameWIP::Status::Types::Status writeOutput(std::span<const std::byte> report) noexcept;

        // Feature reports
        /// @brief Queues a bounded asynchronous Feature-report read.
        [[nodiscard]] GameWIP::Status::Types::Result<std::uint64_t> requestFeatureReport(std::uint8_t reportId) noexcept;

        /// @brief Copies the oldest completed Feature report, or returns WouldBlock.
        [[nodiscard]] GameWIP::Status::Types::Result<FeatureReportCompletion> pollFeatureReport(std::span<std::byte> destination) noexcept;

    private:
        std::unique_ptr<Internal::DeviceConnectionState> state_{};
    };

    /// ------------------------------------------------------------
    /// Device discovery
    /// ------------------------------------------------------------

    /// @brief Enumerates the HID interfaces visible to the current process.
    [[nodiscard]] GameWIP::Status::Types::Result<std::vector<DeviceInfo>> enumerateDevices() noexcept;
} // namespace GameWIP::HID
