/// @file protocol.cpp
/// @brief Parses DualSense report layouts and converts sensor values.

#include "input/extensions/dualsense/internal/protocol.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace GameWIP::Input::Extensions::DualSense::Internal::Protocol
{
    /// ------------------------------------------------------------
    /// Report validation helpers
    /// ------------------------------------------------------------

    namespace
    {
        constexpr std::uint16_t kSonyVendorId = 0x054C;
        constexpr std::uint16_t kDualSenseProductId = 0x0CE6;
        constexpr std::uint16_t kDualSenseEdgeProductId = 0x0DF2;

        constexpr std::size_t kUsbReportSize = 64;
        constexpr std::size_t kBluetoothReportSize = 78;
        constexpr std::size_t kBluetoothSimpleReportSize = 10;
        constexpr std::size_t kCalibrationReportSize = 41;
        constexpr std::size_t kPairingInfoMinimumBytes = 7;

        [[nodiscard]] std::uint16_t readUnsigned16(std::span<const std::byte> bytes, std::size_t offset) noexcept
        {
            return static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset])) |
                   static_cast<std::uint16_t>(static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(bytes[offset + 1])) << 8U);
        }

        [[nodiscard]] std::int16_t readSigned16(std::span<const std::byte> bytes, std::size_t offset) noexcept
        {
            const std::int32_t value = readUnsigned16(bytes, offset);
            return static_cast<std::int16_t>(value >= 0x8000 ? value - 0x10000 : value);
        }

        [[nodiscard]] std::uint32_t readUnsigned32(std::span<const std::byte> bytes, std::size_t offset) noexcept
        {
            std::uint32_t value = 0;
            for(std::size_t index = 0; index < sizeof(value); ++index)
            {
                value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + index])) << (index * 8U);
            }
            return value;
        }

        [[nodiscard]] bool validBluetoothChecksum(std::span<const std::byte> report) noexcept
        {
            if(report.size() != kBluetoothReportSize)
            {
                return false;
            }

            // Bluetooth CRC covers the HID transaction prefix and report bytes before the trailing checksum.
            std::uint32_t checksum = 0xFFFFFFFFU;
            const auto update = [&checksum](std::uint8_t value) noexcept
            {
                checksum ^= value;
                for(int bit = 0; bit < 8; ++bit)
                {
                    const std::uint32_t mask = 0U - (checksum & 1U);
                    checksum = (checksum >> 1U) ^ (0xEDB88320U & mask);
                }
            };

            update(0xA1U);
            for(std::size_t index = 0; index < report.size() - sizeof(std::uint32_t); ++index)
            {
                update(std::to_integer<std::uint8_t>(report[index]));
            }

            return ~checksum == readUnsigned32(report, report.size() - sizeof(std::uint32_t));
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Report identification
    /// ------------------------------------------------------------

    bool isDualSense(const SourceDescriptorView &descriptor) noexcept
    {
        if(descriptor.vendorId != kSonyVendorId || !descriptor.productId.has_value())
        {
            return false;
        }

        return *descriptor.productId == kDualSenseProductId || *descriptor.productId == kDualSenseEdgeProductId;
    }

    bool isDualSenseEdge(const SourceDescriptorView &descriptor) noexcept
    {
        return descriptor.vendorId == kSonyVendorId && descriptor.productId == kDualSenseEdgeProductId;
    }

    bool statePacket(std::span<const std::byte> report, StatePacketView &packet) noexcept
    {
        if(report.empty())
        {
            return false;
        }

        const std::uint8_t reportId = std::to_integer<std::uint8_t>(report.front());
        if(reportId == kStateReportId && report.size() == kUsbReportSize)
        {
            packet = {.stateOffset = 1, .bluetooth = false};
            return true;
        }

        if(reportId == kBluetoothStateReportId && validBluetoothChecksum(report))
        {
            packet = {.stateOffset = 2, .bluetooth = true};
            return true;
        }

        return false;
    }

    bool simpleBluetoothState(std::span<const std::byte> report) noexcept
    {
        if(report.size() < kBluetoothSimpleReportSize || std::to_integer<std::uint8_t>(report.front()) != kStateReportId)
        {
            return false;
        }

        if(report.size() == kBluetoothSimpleReportSize)
        {
            return true;
        }

        if(report.size() != kBluetoothReportSize)
        {
            return false;
        }

        // Some HID sources pad the short Bluetooth report to the collection's maximum input size.
        const std::span<const std::byte> padding = report.subspan(kBluetoothSimpleReportSize);
        return std::all_of(
            padding.begin(),
            padding.end(),
            [](std::byte value)
            {
                return value == std::byte{};
            });
    }

    /// ------------------------------------------------------------
    /// Calibration and pairing data
    /// ------------------------------------------------------------

    bool decodeCalibration(std::span<const std::byte> report, SensorCalibration &calibration) noexcept
    {
        if(report.size() < kCalibrationReportSize || std::to_integer<std::uint8_t>(report.front()) != kCalibrationReportId)
        {
            return false;
        }

        SensorCalibration decoded{};
        const std::int16_t speedPlus = readSigned16(report, 19);
        const std::int16_t speedMinus = readSigned16(report, 21);
        const double gyroNumerator = static_cast<double>(speedPlus + speedMinus) * 1024.0;

        // Gyroscope axes use bias plus two-point sensitivity calibration.
        for(std::size_t axis = 0; axis < 3; ++axis)
        {
            const std::size_t biasOffset = 1 + axis * 2;
            const std::size_t referenceOffset = 7 + axis * 4;
            const std::int16_t bias = readSigned16(report, biasOffset);
            const std::int16_t positive = readSigned16(report, referenceOffset);
            const std::int16_t negative = readSigned16(report, referenceOffset + 2);
            const std::int32_t range = std::abs(static_cast<std::int32_t>(positive) - bias) + std::abs(static_cast<std::int32_t>(negative) - bias);
            if(range == 0)
            {
                return false;
            }

            decoded.axes[axis] = {
                .bias = static_cast<double>(bias),
                .sensitivity = gyroNumerator / static_cast<double>(range),
            };
        }

        // Accelerometer axes use the midpoint and full two-g range.
        for(std::size_t axis = 0; axis < 3; ++axis)
        {
            const std::size_t offset = 23 + axis * 4;
            const std::int16_t positive = readSigned16(report, offset);
            const std::int16_t negative = readSigned16(report, offset + 2);
            const std::int32_t range = static_cast<std::int32_t>(positive) - negative;
            if(range == 0)
            {
                return false;
            }

            decoded.axes[axis + 3] = {
                .bias = static_cast<double>(positive) - static_cast<double>(range) / 2.0,
                .sensitivity = 2.0 * 8192.0 / static_cast<double>(range),
            };
        }

        // Reject malformed or implausible calibration and use nominal sensor scales instead.
        for(std::size_t axis = 0; axis < decoded.axes.size(); ++axis)
        {
            const AxisCalibration &value = decoded.axes[axis];
            const double expected = axis < 3 ? 64.0 : 1.0;
            if(!std::isfinite(value.sensitivity) || std::abs(value.bias) > 1024.0 || std::abs(1.0 - value.sensitivity / expected) > 0.5)
            {
                return false;
            }
        }

        decoded.valid = true;
        calibration = decoded;
        return true;
    }

    bool decodePairingInfo(std::span<const std::byte> report, std::array<char, 12> &address) noexcept
    {
        if(report.size() < kPairingInfoMinimumBytes || std::to_integer<std::uint8_t>(report.front()) != kPairingInfoReportId)
        {
            return false;
        }

        // The pairing report stores the Bluetooth address in little-endian order.
        constexpr std::string_view digits = "0123456789ABCDEF";
        std::array<char, 12> decoded{};
        for(std::size_t addressIndex = 0; addressIndex < decoded.size() / 2; ++addressIndex)
        {
            const std::uint8_t value = std::to_integer<std::uint8_t>(report[6 - addressIndex]);
            decoded[addressIndex * 2] = digits[value >> 4U];
            decoded[addressIndex * 2 + 1] = digits[value & 0x0FU];
        }

        address = decoded;
        return true;
    }

    /// ------------------------------------------------------------
    /// State report decoding
    /// ------------------------------------------------------------

    DecodedState decodeState(std::span<const std::byte> report, const StatePacketView &packet, const SensorCalibration &calibration) noexcept
    {
        DecodedState result{};
        std::array<float, 3> angularVelocity{};
        std::array<float, 3> acceleration{};
        const std::size_t offset = packet.stateOffset;

        // Normalize the six gamepad axes without applying a dead zone.
        const auto normalizeAxis = [&report, offset](std::size_t index) noexcept
        {
            const float value = static_cast<float>(std::to_integer<std::uint8_t>(report[offset + index]));
            return (value - 127.5F) / 127.5F;
        };
        result.gamepad.leftStick = {normalizeAxis(0), normalizeAxis(1)};
        result.gamepad.rightStick = {normalizeAxis(2), normalizeAxis(3)};
        result.gamepad.leftTrigger = static_cast<float>(std::to_integer<std::uint8_t>(report[offset + 4])) / 255.0F;
        result.gamepad.rightTrigger = static_cast<float>(std::to_integer<std::uint8_t>(report[offset + 5])) / 255.0F;

        // Decode the digital controls and retain the original hat value.
        const std::uint8_t buttons0 = std::to_integer<std::uint8_t>(report[offset + 7]);
        const std::uint8_t buttons1 = std::to_integer<std::uint8_t>(report[offset + 8]);
        const std::uint8_t buttons2 = std::to_integer<std::uint8_t>(report[offset + 9]);
        const auto setButton = [&result](ReportButton button, bool pressed) noexcept
        {
            result.gamepad.buttons[static_cast<std::size_t>(button)] = pressed;
        };

        const std::uint8_t hat = buttons0 & 0x0FU;
        result.gamepad.dpadHat = hat;
        setButton(ReportButton::DpadUp, hat == 0 || hat == 1 || hat == 7);
        setButton(ReportButton::DpadRight, hat == 1 || hat == 2 || hat == 3);
        setButton(ReportButton::DpadDown, hat == 3 || hat == 4 || hat == 5);
        setButton(ReportButton::DpadLeft, hat == 5 || hat == 6 || hat == 7);
        setButton(ReportButton::West, (buttons0 & 0x10U) != 0);
        setButton(ReportButton::South, (buttons0 & 0x20U) != 0);
        setButton(ReportButton::East, (buttons0 & 0x40U) != 0);
        setButton(ReportButton::North, (buttons0 & 0x80U) != 0);
        setButton(ReportButton::LeftShoulder, (buttons1 & 0x01U) != 0);
        setButton(ReportButton::RightShoulder, (buttons1 & 0x02U) != 0);
        setButton(ReportButton::LeftTriggerButton, (buttons1 & 0x04U) != 0);
        setButton(ReportButton::RightTriggerButton, (buttons1 & 0x08U) != 0);
        setButton(ReportButton::Capture, (buttons1 & 0x10U) != 0);
        setButton(ReportButton::Start, (buttons1 & 0x20U) != 0);
        setButton(ReportButton::LeftStick, (buttons1 & 0x40U) != 0);
        setButton(ReportButton::RightStick, (buttons1 & 0x80U) != 0);
        setButton(ReportButton::Guide, (buttons2 & 0x01U) != 0);
        setButton(ReportButton::Touchpad, (buttons2 & 0x02U) != 0);
        setButton(ReportButton::Mute, (buttons2 & 0x04U) != 0);
        setButton(ReportButton::Function1, (buttons2 & 0x10U) != 0);
        setButton(ReportButton::Function2, (buttons2 & 0x20U) != 0);
        setButton(ReportButton::LeftPaddle, (buttons2 & 0x40U) != 0);
        setButton(ReportButton::RightPaddle, (buttons2 & 0x80U) != 0);

        // Convert raw sensor counts to radians per second and metres per second squared.
        for(std::size_t axis = 0; axis < 3; ++axis)
        {
            const std::int16_t gyro = readSigned16(report, offset + 15 + axis * 2);
            const std::int16_t accel = readSigned16(report, offset + 21 + axis * 2);
            const double gyroCounts =
                calibration.valid ? (gyro - calibration.axes[axis].bias) * calibration.axes[axis].sensitivity : static_cast<double>(gyro) * 64.0;
            const double accelCounts =
                calibration.valid ? (accel - calibration.axes[axis + 3].bias) * calibration.axes[axis + 3].sensitivity : static_cast<double>(accel);
            angularVelocity[axis] = static_cast<float>(gyroCounts / 1024.0 * std::numbers::pi / 180.0);
            acceleration[axis] = static_cast<float>(accelCounts / 8192.0 * 9.80665);
        }

        result.angularVelocity = {angularVelocity[0], angularVelocity[1], angularVelocity[2]};
        result.acceleration = {acceleration[0], acceleration[1], acceleration[2]};

        // Retain transport sequence and device time in the decoder's internal state.
        result.sequenceNumber = std::to_integer<std::uint8_t>(report[offset + 6]);
        result.sensorTimestamp = readUnsigned32(report, offset + 27);

        // Decode battery status and estimate its percentage.
        const std::uint8_t battery = std::to_integer<std::uint8_t>(report[offset + 52]);
        const std::uint8_t batteryStatus = battery >> 4U;
        const std::uint8_t batteryCapacity = battery & 0x0FU;
        result.batteryStatus = batteryStatus;
        result.batteryCapacity = batteryCapacity;

        if(batteryStatus == 0x0U || batteryStatus == 0x1U)
        {
            result.batteryLevelPercent = static_cast<std::uint8_t>(std::min<unsigned int>(batteryCapacity * 10U + 5U, 100U));
        }
        else if(batteryStatus == 0x2U)
        {
            result.batteryLevelPercent = 100;
        }

        // Decode headset connection and mute flags.
        const std::uint8_t headsetStatus = std::to_integer<std::uint8_t>(report[offset + 53]);
        result.headphoneConnected = (headsetStatus & 0x01U) != 0;
        result.microphoneConnected = (headsetStatus & 0x02U) != 0;
        result.microphoneMuted = (headsetStatus & 0x04U) != 0;

        // Decode contact identity and pixel position; inactive coordinates are not valid.
        for(std::size_t contact = 0; contact < result.contacts.size(); ++contact)
        {
            const std::size_t contactOffset = offset + 32 + contact * 4;
            const std::uint8_t flags = std::to_integer<std::uint8_t>(report[contactOffset]);
            TouchContact &decoded = result.contacts[contact];
            const std::uint32_t flagBits = flags;
            decoded.active = (flagBits & 0x80U) == 0;
            decoded.identifier = static_cast<std::uint8_t>(flagBits & 0x7FU);
            if(decoded.active)
            {
                const std::uint8_t xLow = std::to_integer<std::uint8_t>(report[contactOffset + 1]);
                const std::uint8_t xyMiddle = std::to_integer<std::uint8_t>(report[contactOffset + 2]);
                const std::uint8_t yHigh = std::to_integer<std::uint8_t>(report[contactOffset + 3]);
                decoded.position = {
                    static_cast<std::uint64_t>(static_cast<std::uint32_t>(xLow) | (static_cast<std::uint32_t>(xyMiddle & 0x0FU) << 8U)),
                    static_cast<std::uint64_t>((static_cast<std::uint32_t>(xyMiddle) >> 4U) | (static_cast<std::uint32_t>(yHigh) << 4U)),
                };
            }
        }
        return result;
    }
} // namespace GameWIP::Input::Extensions::DualSense::Internal::Protocol
