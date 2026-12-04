/// @file backend.h
/// @brief Private native transport contract for HID device discovery and I/O.

#pragma once

#include "hid/device.h"
#include "hid/types.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <span>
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

        /// @brief Sends one native Output report.
        [[nodiscard]] virtual GameWIP::Status::Types::Status writeOutput(std::span<const std::byte> report) noexcept = 0;

        /// @brief Reads one requested Feature report into its prepared report buffer.
        [[nodiscard]] virtual GameWIP::Status::Types::Status getFeature(std::span<std::byte> report) noexcept = 0;
    };

    /// ------------------------------------------------------------
    /// Open device and platform entry points
    /// ------------------------------------------------------------

    struct OpenedDevice
    {
        // Native connection
        std::unique_ptr<NativeConnection> connection{};

        // Parsed device information
        DeviceInfo info{};
        Types::Descriptor descriptor{};
    };

    /// @brief Enumerates HID interfaces visible to the selected backend.
    [[nodiscard]] GameWIP::Status::Types::Result<std::vector<DeviceInfo>> enumerateDevices() noexcept;

    /// @brief Opens one device path and returns its parsed descriptor and native connection.
    [[nodiscard]] GameWIP::Status::Types::Result<OpenedDevice> openDevice(
        std::string_view path,
        std::size_t maximumFeatureReportBytes) noexcept;
} // namespace GameWIP::HID::Platform
