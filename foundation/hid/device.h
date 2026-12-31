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

namespace GameWIP::HID::Types
{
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
        bool accessible = false; ///< Whether discovery opened its platform probe handle; requested report access can still fail.
    };

    /// ------------------------------------------------------------
    /// Feature-report requests
    /// ------------------------------------------------------------

    /// @brief Bounds for queued Feature-report operations.
    struct DeviceConfiguration
    {
        std::size_t maximumPendingFeatureRequests = 8; ///< Maximum queued, active, and completed operations.
        std::size_t maximumFeatureReportBytes = 4096;  ///< Maximum bytes retained for one report.
    };

    /// @brief Result of an asynchronously completed Feature-report operation.
    struct FeatureReportCompletion
    {
        std::uint64_t requestId = 0;                      ///< Request token returned by a Feature-report request.
        GameWIP::Status::Types::Status operationStatus{}; ///< Device operation status; may be a failure.
        std::size_t bytesWritten = 0;                     ///< Bytes read into the caller's destination or written to the device.
    };
} // namespace GameWIP::HID::Types

namespace GameWIP::HID
{
    namespace Internal
    {
        class DeviceConnectionState;
        class DeviceMonitorState;
    } // namespace Internal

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
        [[nodiscard]] GameWIP::Status::Types::Result<void> open(
            const Types::DeviceInfo &device,
            Types::DeviceConfiguration configuration = {}) noexcept;

        /// @brief Closes the interface, stops the Feature worker, and cancels queued requests.
        void close() noexcept;

        /// @brief Reports whether an interface is open.
        [[nodiscard]] bool isOpen() const noexcept;

        /// @brief Returns the opened device's metadata while connected.
        [[nodiscard]] const Types::DeviceInfo *info() const noexcept;

        /// @brief Returns the portable report layout while connected.
        [[nodiscard]] const Types::Descriptor *descriptor() const noexcept;

        // Input and Output reports
        /// @brief Reads one Input report into caller storage.
        /// @details A zero timeout polls without waiting. Returns `WouldBlock` when no report is ready and `ResourceBusy` when another HID
        /// operation owns the transport.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> readInput(
            std::span<std::byte> destination,
            std::chrono::milliseconds timeout) noexcept;

        /// @brief Decodes one previously read Input report using the opened descriptor.
        /// @param reportBytes Complete report returned by readInput.
        /// @param destination Caller-owned storage sized for maximumDecodedInputValues.
        /// @return Number of decoded scalar values, or a failure if the report cannot be decoded.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> decodeInputReport(
            std::span<const std::byte> reportBytes,
            std::span<Types::DecodedInputValue> destination) const noexcept;

        /// @brief Writes one Output report.
        [[nodiscard]] GameWIP::Status::Types::Result<void> writeOutput(std::span<const std::byte> report) noexcept;

        // Feature reports
        /// @brief Queues a bounded asynchronous Feature-report read.
        /// @details The first accepted request allocates queue storage and starts one worker for this connection.
        [[nodiscard]] GameWIP::Status::Types::Result<std::uint64_t> requestFeatureReport(std::uint8_t reportId) noexcept;

        /// @brief Queues a bounded asynchronous Feature-report write.
        /// @param report Complete Feature report, including its report ID when the descriptor uses report IDs.
        /// @details The report is validated and copied before the request is accepted. Poll its completion with pollFeatureReport().
        [[nodiscard]] GameWIP::Status::Types::Result<std::uint64_t> requestFeatureReportWrite(std::span<const std::byte> report) noexcept;

        /// @brief Copies the oldest completed Feature operation, or returns WouldBlock.
        /// @details Successful reads copy report bytes to destination. Successful writes report their written byte count without copying bytes.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::FeatureReportCompletion> pollFeatureReport(std::span<std::byte> destination) noexcept;

    private:
        std::unique_ptr<Internal::DeviceConnectionState> state_{};
    };

    /// ------------------------------------------------------------
    /// Device discovery
    /// ------------------------------------------------------------

    /// @brief Enumerates the HID interfaces visible to the current process.
    [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>> enumerateDevices() noexcept;

    /// @brief Monitors HID interfaces without blocking the caller during discovery.
    /// @details The first snapshot is enumerated in the background. Native device notifications trigger later snapshots. Discovery does not
    /// periodically scan when a notification source is unavailable.
    class DeviceMonitor final
    {
    public:
        // Monitor lifetime
        DeviceMonitor() noexcept;
        ~DeviceMonitor();
        DeviceMonitor(const DeviceMonitor &) = delete;
        DeviceMonitor &operator=(const DeviceMonitor &) = delete;
        /// @brief Transfers the monitor and its worker state from another instance.
        DeviceMonitor(DeviceMonitor &&) noexcept;
        /// @brief Replaces this monitor with the worker state owned by another instance.
        DeviceMonitor &operator=(DeviceMonitor &&) noexcept;

        /// @brief Starts asynchronous discovery and device-change monitoring.
        [[nodiscard]] GameWIP::Status::Types::Result<void> open() noexcept;

        /// @brief Stops discovery and joins its worker.
        void close() noexcept;

        /// @brief Takes a completed device snapshot without waiting.
        /// @details Returns `false` when no snapshot is ready. A successful update replaces `destination`.
        [[nodiscard]] GameWIP::Status::Types::Result<bool> poll(std::vector<Types::DeviceInfo> &destination) noexcept;

        /// @brief Reports whether the monitor is open.
        [[nodiscard]] bool isOpen() const noexcept;

    private:
        std::unique_ptr<Internal::DeviceMonitorState> state_{};
    };
} // namespace GameWIP::HID
