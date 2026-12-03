/// @file native_connection.h
/// @brief Private platform transport contract for HID device I/O.
#pragma once

#include "hid/device.h"
#include "hid/types.h"

#include <chrono>
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace GameWIP::HID::Device::Internal
{
    /// ------------------------------------------------------------
    /// Native report transport
    /// ------------------------------------------------------------

    class NativeConnection
    {
    public:
        virtual ~NativeConnection() = default;

        // Report I/O
        [[nodiscard]] virtual GameWIP::Status::Types::Result<std::size_t> readInput(
            std::span<std::byte> destination,
            std::chrono::milliseconds timeout) noexcept = 0;

        [[nodiscard]] virtual GameWIP::Status::Types::Status writeOutput(std::span<const std::byte> report) noexcept = 0;

        [[nodiscard]] virtual GameWIP::Status::Types::Status getFeature(std::span<std::byte> report) noexcept = 0;
    };

    /// ------------------------------------------------------------
    /// Open device and platform entry points
    /// ------------------------------------------------------------

    struct OpenedDevice
    {
        std::unique_ptr<NativeConnection> connection{};
        DeviceInfo info{};
        Types::Descriptor descriptor{};
    };

    [[nodiscard]] GameWIP::Status::Types::Result<std::vector<DeviceInfo>> enumeratePlatformDevices() noexcept;
    [[nodiscard]] GameWIP::Status::Types::Result<OpenedDevice> openPlatformDevice(
        std::string_view path,
        std::size_t maximumFeatureReportBytes) noexcept;
} // namespace GameWIP::HID::Device::Internal
