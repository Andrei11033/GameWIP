/// @file backend.h
/// @brief Private native transport contract for HID device discovery and I/O.

#pragma once

#include "hid/device.h"
#include "hid/types.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <span>
#include <stop_token>
#include <string_view>
#include <vector>

namespace GameWIP::HID::Platform
{
    /// ------------------------------------------------------------
    /// Native report transport
    /// ------------------------------------------------------------

    class NativeConnection
    {
    public:
        virtual ~NativeConnection() = default;

        // Report I/O
        /// @brief Reads one native Input report before the timeout expires.
        [[nodiscard]] virtual GameWIP::Status::Types::Result<std::size_t> readInput(
            std::span<std::byte> destination,
            std::chrono::milliseconds timeout) noexcept = 0;

        /// @brief Decodes a native-capability report when its bit layout is not available portably.
        [[nodiscard]] virtual GameWIP::Status::Types::Result<std::size_t> decodeInputReport(
            const Types::Descriptor &descriptor,
            std::span<const std::byte> report,
            std::span<Types::DecodedInputValue> destination) noexcept
        {
            static_cast<void>(descriptor);
            static_cast<void>(report);
            static_cast<void>(destination);
            return GameWIP::Status::Types::Result<std::size_t>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::Unsupported));
        }

        /// @brief Sends one native Output report.
        [[nodiscard]] virtual GameWIP::Status::Types::Status writeOutput(std::span<const std::byte> report) noexcept = 0;

        /// @brief Reads one requested Feature report into its prepared report buffer.
        [[nodiscard]] virtual GameWIP::Status::Types::Status getFeature(std::span<std::byte> report) noexcept = 0;

        /// @brief Writes one complete Feature report from its prepared report buffer.
        [[nodiscard]] virtual GameWIP::Status::Types::Status setFeature(std::span<const std::byte> report) noexcept = 0;
    };

    /// @brief Waits for native HID interface changes without polling the caller thread.
    class NativeDeviceMonitor
    {
    public:
        virtual ~NativeDeviceMonitor() = default;

        /// @brief Waits for a device change or cancellation.
        [[nodiscard]] virtual GameWIP::Status::Types::Result<bool> waitForChange(std::stop_token stopToken) noexcept = 0;
    };

    /// ------------------------------------------------------------
    /// Open device and platform entry points
    /// ------------------------------------------------------------

    struct OpenedDevice
    {
        // Native connection
        std::unique_ptr<NativeConnection> connection{};

        // Parsed device information
        Types::DeviceInfo info{};
        Types::Descriptor descriptor{};
    };

    /// @brief Enumerates HID interfaces visible to the selected backend.
    [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>> enumerateDevices() noexcept;

    /// @brief Opens a native notification source for HID interface changes.
    [[nodiscard]] GameWIP::Status::Types::Result<std::unique_ptr<NativeDeviceMonitor>> openDeviceMonitor() noexcept;

    /// @brief Opens one device path and returns its parsed descriptor and native connection.
    [[nodiscard]] GameWIP::Status::Types::Result<OpenedDevice> openDevice(std::string_view path, std::size_t maximumFeatureReportBytes) noexcept;
} // namespace GameWIP::HID::Platform
