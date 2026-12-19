/// @file dualsense_test.cpp
/// @brief Deterministic DualSense report parsing and calibration tests.

#include "validation/tests/dualsense/dualsense_test.h"

#include "input/extensions/dualsense/internal/decoder_controls.h"
#include "input/extensions/dualsense/internal/decoder_impl.h"
#include "input/extensions/dualsense/internal/protocol.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string_view>
#include <vector>

namespace
{
    namespace Input = GameWIP::Input;
    namespace DecoderInternal = GameWIP::Input::Extensions::DualSense::Internal;
    namespace Protocol = GameWIP::Input::Extensions::DualSense::Internal::Protocol;
    namespace TestSupport = GameWIP::TestSupport;

    void writeSigned16(std::span<std::byte> bytes, std::size_t offset, std::int16_t value) noexcept
    {
        const std::uint16_t encoded = static_cast<std::uint16_t>(value);
        bytes[offset] = static_cast<std::byte>(encoded & 0xFFU);
        bytes[offset + 1] = static_cast<std::byte>(encoded >> 8U);
    }

    void writeBluetoothChecksum(std::span<std::byte> report) noexcept
    {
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
        for(std::size_t index = 0; index < report.size() - sizeof(checksum); ++index)
        {
            update(std::to_integer<std::uint8_t>(report[index]));
        }

        checksum = ~checksum;
        for(std::size_t index = 0; index < sizeof(checksum); ++index)
        {
            report[report.size() - sizeof(checksum) + index] = static_cast<std::byte>(checksum >> (index * 8U));
        }
    }

    [[nodiscard]] std::array<std::byte, 41> calibrationReport() noexcept
    {
        std::array<std::byte, 41> report{};
        report[0] = static_cast<std::byte>(Protocol::kCalibrationReportId);

        constexpr std::array<std::int16_t, 3> biases{10, -20, 30};
        for(std::size_t axis = 0; axis < biases.size(); ++axis)
        {
            const std::size_t biasOffset = 1 + axis * 2;
            const std::size_t referenceOffset = 7 + axis * 4;
            writeSigned16(report, biasOffset, biases[axis]);
            writeSigned16(report, referenceOffset, static_cast<std::int16_t>(biases[axis] + 1024));
            writeSigned16(report, referenceOffset + 2, static_cast<std::int16_t>(biases[axis] - 1024));
        }

        writeSigned16(report, 19, 64);
        writeSigned16(report, 21, 64);
        for(std::size_t axis = 0; axis < 3; ++axis)
        {
            const std::size_t offset = 23 + axis * 4;
            writeSigned16(report, offset, 8192);
            writeSigned16(report, offset + 2, -8192);
        }

        return report;
    }

    void testDeviceAndReportIdentification(TestSupport::Context &context)
    {
        const Input::SourceDescriptorView dualSense{
            .vendorId = 0x054C,
            .productId = 0x0CE6,
        };
        static_cast<void>(context.expectTrue("DualSense is recognized", Protocol::isDualSense(dualSense)));

        const Input::SourceDescriptorView edge{
            .vendorId = 0x054C,
            .productId = 0x0DF2,
        };
        static_cast<void>(context.expectTrue("DualSense Edge is recognized", Protocol::isDualSense(edge)));

        const Input::SourceDescriptorView otherVendor{
            .vendorId = 0x1234,
            .productId = 0x0CE6,
        };
        static_cast<void>(context.expectTrue("matching product from another vendor is ignored", !Protocol::isDualSense(otherVendor)));

        std::array<std::byte, 64> usbReport{};
        usbReport[0] = static_cast<std::byte>(Protocol::kStateReportId);
        Protocol::StatePacketView packet{};
        static_cast<void>(context.expectTrue("full USB state report is recognized", Protocol::statePacket(usbReport, packet)));
        static_cast<void>(context.expectEq("USB state starts after its report ID", std::size_t{1}, packet.stateOffset));

        std::array<std::byte, 78> bluetoothReport{};
        bluetoothReport[0] = static_cast<std::byte>(Protocol::kBluetoothStateReportId);
        bluetoothReport[74] = std::byte{0x9D};
        bluetoothReport[75] = std::byte{0x51};
        bluetoothReport[76] = std::byte{0x9C};
        bluetoothReport[77] = std::byte{0x1C};
        static_cast<void>(context.expectTrue("valid Bluetooth CRC is accepted", Protocol::statePacket(bluetoothReport, packet)));
        static_cast<void>(context.expectEq("Bluetooth state skips its transport prefix", std::size_t{2}, packet.stateOffset));

        bluetoothReport[10] = std::byte{0x01};
        static_cast<void>(context.expectTrue("invalid Bluetooth CRC is rejected", !Protocol::statePacket(bluetoothReport, packet)));
        const std::array simpleReport{
            static_cast<std::byte>(Protocol::kStateReportId),
            std::byte{},
            std::byte{},
            std::byte{},
            std::byte{},
            std::byte{},
            std::byte{},
            std::byte{},
            std::byte{},
            std::byte{}};
        static_cast<void>(context.expectTrue("short Bluetooth state report is recognized", Protocol::simpleBluetoothState(simpleReport)));

        std::array<std::byte, 78> paddedSimpleReport{};
        paddedSimpleReport[0] = static_cast<std::byte>(Protocol::kStateReportId);
        paddedSimpleReport[1] = std::byte{0x7F};
        static_cast<void>(context.expectTrue("zero-padded Bluetooth state report is recognized", Protocol::simpleBluetoothState(paddedSimpleReport)));

        paddedSimpleReport.back() = std::byte{0x01};
        static_cast<void>(
            context.expectTrue("nonzero-padded Bluetooth state report is rejected", !Protocol::simpleBluetoothState(paddedSimpleReport)));
    }

    void testTouchControlLabels(TestSupport::Context &context)
    {
        using GameWIP::Input::Extensions::DualSense::Internal::Controls::kTouchContacts;

        static_cast<void>(context.expectEq("touch contact count", std::size_t{2}, kTouchContacts.size()));
        static_cast<void>(context.expectEq("first touch active label", std::string_view{"Touch contact 1 active"}, kTouchContacts[0].activeName));
        static_cast<void>(
            context.expectEq("first touch identifier label", std::string_view{"Touch contact 1 identifier"}, kTouchContacts[0].identifierName));
        static_cast<void>(
            context.expectEq("first touch position label", std::string_view{"Touch contact 1 position"}, kTouchContacts[0].positionName));
        static_cast<void>(context.expectEq("first touch active key", std::string_view{"touchpad.contact.0.active"}, kTouchContacts[0].activeKey));
        static_cast<void>(
            context.expectEq("first touch identifier key", std::string_view{"touchpad.contact.0.identifier"}, kTouchContacts[0].identifierKey));
        static_cast<void>(
            context.expectEq("first touch position key", std::string_view{"touchpad.contact.0.position"}, kTouchContacts[0].positionKey));
        static_cast<void>(context.expectEq("second touch active label", std::string_view{"Touch contact 2 active"}, kTouchContacts[1].activeName));
        static_cast<void>(
            context.expectEq("second touch identifier label", std::string_view{"Touch contact 2 identifier"}, kTouchContacts[1].identifierName));
        static_cast<void>(
            context.expectEq("second touch position label", std::string_view{"Touch contact 2 position"}, kTouchContacts[1].positionName));
        static_cast<void>(context.expectEq("second touch active key", std::string_view{"touchpad.contact.1.active"}, kTouchContacts[1].activeKey));
        static_cast<void>(
            context.expectEq("second touch identifier key", std::string_view{"touchpad.contact.1.identifier"}, kTouchContacts[1].identifierKey));
        static_cast<void>(
            context.expectEq("second touch position key", std::string_view{"touchpad.contact.1.position"}, kTouchContacts[1].positionKey));
    }

    void testGamepadState(TestSupport::Context &context)
    {
        std::array<std::byte, 64> usbReport{};
        usbReport[0] = static_cast<std::byte>(Protocol::kStateReportId);
        Protocol::StatePacketView packet{};
        if(!context.expectTrue("gamepad USB report is recognized", Protocol::statePacket(usbReport, packet)))
        {
            return;
        }

        // Encode distinct axes, triggers, face buttons, D-pad, and Edge controls.
        usbReport[packet.stateOffset] = std::byte{0};
        usbReport[packet.stateOffset + 1] = std::byte{128};
        usbReport[packet.stateOffset + 2] = std::byte{255};
        usbReport[packet.stateOffset + 3] = std::byte{0};
        usbReport[packet.stateOffset + 4] = std::byte{64};
        usbReport[packet.stateOffset + 5] = std::byte{255};
        usbReport[packet.stateOffset + 7] = std::byte{0xB1};
        usbReport[packet.stateOffset + 8] = std::byte{0xA5};
        usbReport[packet.stateOffset + 9] = std::byte{0x95};

        const Protocol::DecodedState usbState = Protocol::decodeState(usbReport, packet, {});
        const auto pressed = [&usbState](Protocol::ReportButton button)
        {
            return usbState.gamepad.buttons[static_cast<std::size_t>(button)];
        };

        static_cast<void>(context.expectNear("left stick X normalizes to -1", -1.0, static_cast<double>(usbState.gamepad.leftStick.x), 0.00001));
        static_cast<void>(
            context.expectNear("left stick Y keeps report quantization", 0.00392157, static_cast<double>(usbState.gamepad.leftStick.y), 0.00001));
        static_cast<void>(context.expectNear("right stick X normalizes to 1", 1.0, static_cast<double>(usbState.gamepad.rightStick.x), 0.00001));
        static_cast<void>(context.expectNear("right stick Y normalizes to -1", -1.0, static_cast<double>(usbState.gamepad.rightStick.y), 0.00001));
        static_cast<void>(context.expectNear(
            "left trigger normalizes to its report range",
            64.0 / 255.0,
            static_cast<double>(usbState.gamepad.leftTrigger),
            0.00001));
        static_cast<void>(context.expectNear("right trigger normalizes to 1", 1.0, static_cast<double>(usbState.gamepad.rightTrigger), 0.00001));
        static_cast<void>(context.expectEq("diagonal hat value is preserved", std::uint8_t{1}, usbState.gamepad.dpadHat));

        // Verify every digital bit represented by the full state report.
        struct ButtonCase
        {
            Protocol::ReportButton button{};
            std::string_view name{};
            bool expected = false;
        };
        constexpr std::array buttonCases{
            ButtonCase{Protocol::ReportButton::South, "South", true},
            ButtonCase{Protocol::ReportButton::East, "East", false},
            ButtonCase{Protocol::ReportButton::West, "West", true},
            ButtonCase{Protocol::ReportButton::North, "North", true},
            ButtonCase{Protocol::ReportButton::DpadUp, "D-pad up", true},
            ButtonCase{Protocol::ReportButton::DpadRight, "D-pad right", true},
            ButtonCase{Protocol::ReportButton::DpadDown, "D-pad down", false},
            ButtonCase{Protocol::ReportButton::DpadLeft, "D-pad left", false},
            ButtonCase{Protocol::ReportButton::LeftShoulder, "Left shoulder", true},
            ButtonCase{Protocol::ReportButton::RightShoulder, "Right shoulder", false},
            ButtonCase{Protocol::ReportButton::LeftTriggerButton, "Left trigger button", true},
            ButtonCase{Protocol::ReportButton::RightTriggerButton, "Right trigger button", false},
            ButtonCase{Protocol::ReportButton::Capture, "Capture", false},
            ButtonCase{Protocol::ReportButton::Start, "Start", true},
            ButtonCase{Protocol::ReportButton::LeftStick, "Left stick button", false},
            ButtonCase{Protocol::ReportButton::RightStick, "Right stick button", true},
            ButtonCase{Protocol::ReportButton::Guide, "Guide", true},
            ButtonCase{Protocol::ReportButton::Touchpad, "Touchpad button", false},
            ButtonCase{Protocol::ReportButton::Mute, "Mute", true},
            ButtonCase{Protocol::ReportButton::LeftPaddle, "Left paddle", false},
            ButtonCase{Protocol::ReportButton::RightPaddle, "Right paddle", true},
            ButtonCase{Protocol::ReportButton::Function1, "Function button 1", true},
            ButtonCase{Protocol::ReportButton::Function2, "Function button 2", false},
        };
        for(const ButtonCase &button : buttonCases)
        {
            static_cast<void>(context.expectEq(std::format("{} report bit", button.name), button.expected, pressed(button.button)));
        }

        // The same state bytes decode identically when carried by Bluetooth.
        std::array<std::byte, 78> bluetoothReport{};
        bluetoothReport[0] = static_cast<std::byte>(Protocol::kBluetoothStateReportId);
        for(std::size_t index = 0; index < usbReport.size() - 1; ++index)
        {
            bluetoothReport[index + 2] = usbReport[index + 1];
        }
        writeBluetoothChecksum(bluetoothReport);
        if(!context.expectTrue("equivalent Bluetooth gamepad report is recognized", Protocol::statePacket(bluetoothReport, packet)))
        {
            return;
        }

        const Protocol::DecodedState bluetoothState = Protocol::decodeState(bluetoothReport, packet, {});
        static_cast<void>(context.expectEq("Bluetooth preserves the D-pad hat", usbState.gamepad.dpadHat, bluetoothState.gamepad.dpadHat));
        static_cast<void>(context.expectEq("Bluetooth preserves decoded button states", usbState.gamepad.buttons, bluetoothState.gamepad.buttons));
        static_cast<void>(context.expectNear(
            "Bluetooth preserves the left stick value",
            static_cast<double>(usbState.gamepad.leftStick.x),
            static_cast<double>(bluetoothState.gamepad.leftStick.x),
            0.00001));
        static_cast<void>(context.expectNear(
            "Bluetooth preserves the trigger value",
            static_cast<double>(usbState.gamepad.rightTrigger),
            static_cast<double>(bluetoothState.gamepad.rightTrigger),
            0.00001));

        // Null and reserved hats retain their value without pressing directions.
        Protocol::StatePacketView usbPacket{};
        if(!context.expectTrue("neutral hat USB report remains valid", Protocol::statePacket(usbReport, usbPacket)))
        {
            return;
        }
        usbReport[usbPacket.stateOffset + 7] = std::byte{0x0F};
        if(!context.expectTrue("reserved hat USB report remains valid", Protocol::statePacket(usbReport, usbPacket)))
        {
            return;
        }
        const Protocol::DecodedState neutralState = Protocol::decodeState(usbReport, usbPacket, {});
        static_cast<void>(context.expectEq("neutral hat value is preserved", std::uint8_t{0x0F}, neutralState.gamepad.dpadHat));
        static_cast<void>(context.expectTrue(
            "neutral hat leaves every direction clear",
            !neutralState.gamepad.buttons[static_cast<std::size_t>(Protocol::ReportButton::DpadUp)] &&
                !neutralState.gamepad.buttons[static_cast<std::size_t>(Protocol::ReportButton::DpadRight)] &&
                !neutralState.gamepad.buttons[static_cast<std::size_t>(Protocol::ReportButton::DpadDown)] &&
                !neutralState.gamepad.buttons[static_cast<std::size_t>(Protocol::ReportButton::DpadLeft)]));
    }

    void testCalibrationAndSensorConversion(TestSupport::Context &context)
    {
        Protocol::SensorCalibration calibration{};
        const auto report = calibrationReport();
        if(!context.expectTrue("valid calibration report is accepted", Protocol::decodeCalibration(report, calibration)))
        {
            return;
        }

        static_cast<void>(context.expectTrue("calibration is marked valid", calibration.valid));
        static_cast<void>(context.expectNear("gyro X bias is retained", 10.0, calibration.axes[0].bias, 0.00001));
        static_cast<void>(context.expectNear("gyro Y bias is retained", -20.0, calibration.axes[1].bias, 0.00001));
        static_cast<void>(context.expectNear("gyro Z bias is retained", 30.0, calibration.axes[2].bias, 0.00001));
        static_cast<void>(context.expectNear("gyro sensitivity uses the two-point scale", 64.0, calibration.axes[0].sensitivity, 0.00001));

        auto invalidReport = report;
        writeSigned16(invalidReport, 7, 10);
        writeSigned16(invalidReport, 9, 10);
        static_cast<void>(context.expectTrue("invalid calibration is rejected", !Protocol::decodeCalibration(invalidReport, calibration)));
        static_cast<void>(context.expectNear("rejected calibration preserves the last valid bias", 10.0, calibration.axes[0].bias, 0.00001));

        std::array<std::byte, 64> usbReport{};
        usbReport[0] = static_cast<std::byte>(Protocol::kStateReportId);
        Protocol::StatePacketView packet{};
        if(!context.expectTrue("sensor report is recognized", Protocol::statePacket(usbReport, packet)))
        {
            return;
        }

        writeSigned16(usbReport, packet.stateOffset + 15, 74);
        writeSigned16(usbReport, packet.stateOffset + 17, 44);
        writeSigned16(usbReport, packet.stateOffset + 19, 94);
        writeSigned16(usbReport, packet.stateOffset + 21, 8192);
        writeSigned16(usbReport, packet.stateOffset + 23, 0);
        writeSigned16(usbReport, packet.stateOffset + 25, -8192);

        const std::size_t touchOffset = packet.stateOffset + 32;
        usbReport[touchOffset] = std::byte{0x00};
        usbReport[touchOffset + 1] = std::byte{0x34};
        usbReport[touchOffset + 2] = std::byte{0xA2};
        usbReport[touchOffset + 3] = std::byte{0x56};
        usbReport[touchOffset + 4] = std::byte{0x80};

        const Protocol::DecodedState decoded = Protocol::decodeState(usbReport, packet, calibration);
        constexpr double kDegreesToRadians = 3.14159265358979323846 / 180.0;
        static_cast<void>(context.expectNear(
            "gyro bias is removed before unit conversion",
            4.0 * kDegreesToRadians,
            static_cast<double>(decoded.angularVelocity.x),
            0.00001));
        static_cast<void>(
            context.expectNear("accelerometer X converts to m/s squared", 9.80665, static_cast<double>(decoded.acceleration.x), 0.0001));
        static_cast<void>(context.expectNear("accelerometer Y converts to m/s squared", 0.0, static_cast<double>(decoded.acceleration.y), 0.0001));
        static_cast<void>(context.expectNear("accelerometer Z preserves its sign", -9.80665, static_cast<double>(decoded.acceleration.z), 0.0001));
        static_cast<void>(context.expectEq("first touch contact is active", true, decoded.contacts[0].active));
        static_cast<void>(context.expectEq("first contact X is decoded as 12-bit", std::uint64_t{0x234}, decoded.contacts[0].position.x));
        static_cast<void>(context.expectEq("first contact Y is decoded as 12-bit", std::uint64_t{0x56A}, decoded.contacts[0].position.y));
        static_cast<void>(context.expectEq("inactive touch contact stays inactive", false, decoded.contacts[1].active));
    }

    void testBatteryAndBluetoothSequence(TestSupport::Context &context)
    {
        std::array<std::byte, 78> report{};
        report[0] = static_cast<std::byte>(Protocol::kBluetoothStateReportId);
        writeBluetoothChecksum(report);

        Protocol::StatePacketView packet{};
        if(!context.expectTrue("Bluetooth battery report is recognized", Protocol::statePacket(report, packet)))
        {
            return;
        }

        // Decode the report clock and headset flags alongside battery status.
        report[packet.stateOffset + 27] = std::byte{0x78};
        report[packet.stateOffset + 28] = std::byte{0x56};
        report[packet.stateOffset + 29] = std::byte{0x34};
        report[packet.stateOffset + 30] = std::byte{0x12};
        report[packet.stateOffset + 53] = std::byte{0x05};

        // Battery status occupies the high nibble; capacity occupies the low nibble.
        struct BatteryCase
        {
            std::uint8_t status = 0;
            std::uint8_t capacity = 0;
            std::uint8_t expectedPercent = 0;
        };
        constexpr std::array cases{
            BatteryCase{.status = 0x0, .capacity = 0x0, .expectedPercent = 5},
            BatteryCase{.status = 0x1, .capacity = 0x4, .expectedPercent = 45},
            BatteryCase{.status = 0x2, .capacity = 0x0, .expectedPercent = 100},
            BatteryCase{.status = 0xA, .capacity = 0x7, .expectedPercent = 0},
            BatteryCase{.status = 0xB, .capacity = 0x7, .expectedPercent = 0},
            BatteryCase{.status = 0xF, .capacity = 0x7, .expectedPercent = 0},
        };

        for(const BatteryCase &battery : cases)
        {
            report[packet.stateOffset + 52] =
                static_cast<std::byte>((static_cast<std::uint32_t>(battery.status) << 4U) | static_cast<std::uint32_t>(battery.capacity));
            writeBluetoothChecksum(report);

            Protocol::StatePacketView checkedPacket{};
            if(!context.expectTrue("Bluetooth battery checksum remains valid", Protocol::statePacket(report, checkedPacket)))
            {
                return;
            }

            const Protocol::DecodedState decoded = Protocol::decodeState(report, checkedPacket, {});
            static_cast<void>(context.expectEq("battery status preserves its protocol code", battery.status, decoded.batteryStatus));
            static_cast<void>(context.expectEq("battery capacity preserves its protocol nibble", battery.capacity, decoded.batteryCapacity));
            static_cast<void>(
                context.expectEq("battery percentage follows the protocol range", battery.expectedPercent, decoded.batteryLevelPercent));
            static_cast<void>(
                context.expectEq("sensor timestamp preserves its little-endian value", std::uint32_t{0x12345678}, decoded.sensorTimestamp));
            static_cast<void>(context.expectEq("headphone state is decoded", true, decoded.headphoneConnected));
            static_cast<void>(context.expectEq("microphone connection state is decoded", false, decoded.microphoneConnected));
            static_cast<void>(context.expectEq("microphone mute state is decoded", true, decoded.microphoneMuted));
        }

        report[packet.stateOffset + 6] = std::byte{0xA5};
        writeBluetoothChecksum(report);
        const Protocol::DecodedState decoded = Protocol::decodeState(report, packet, {});
        static_cast<void>(context.expectEq("Bluetooth sequence byte is retained intact", std::uint8_t{0xA5}, decoded.sequenceNumber));
    }

    void testBluetoothSensorAndTouchLayout(TestSupport::Context &context)
    {
        std::array<std::byte, 78> report{};
        report[0] = static_cast<std::byte>(Protocol::kBluetoothStateReportId);

        writeBluetoothChecksum(report);

        Protocol::StatePacketView packet{};
        if(!context.expectTrue("Bluetooth sensor report passes validation", Protocol::statePacket(report, packet)))
        {
            return;
        }
        static_cast<void>(context.expectEq("Bluetooth state skips its transport prefix", std::size_t{2}, packet.stateOffset));

        writeSigned16(report, packet.stateOffset + 15, 74);
        writeSigned16(report, packet.stateOffset + 21, 8192);

        const std::size_t touchOffset = packet.stateOffset + 32;
        report[touchOffset] = std::byte{0x00};
        report[touchOffset + 1] = std::byte{0x34};
        report[touchOffset + 2] = std::byte{0xA2};
        report[touchOffset + 3] = std::byte{0x56};
        report[touchOffset + 4] = std::byte{0x80};
        writeBluetoothChecksum(report);

        if(!context.expectTrue("Bluetooth sensor report with populated controls passes validation", Protocol::statePacket(report, packet)))
        {
            return;
        }

        const Protocol::DecodedState decoded = Protocol::decodeState(report, packet, {});
        constexpr double kDegreesToRadians = 3.14159265358979323846 / 180.0;
        static_cast<void>(context.expectNear(
            "Bluetooth gyro uses the two-byte report prefix",
            4.625 * kDegreesToRadians,
            static_cast<double>(decoded.angularVelocity.x),
            0.00001));
        static_cast<void>(context.expectNear(
            "Bluetooth accelerometer uses the two-byte report prefix",
            9.80665,
            static_cast<double>(decoded.acceleration.x),
            0.0001));
        static_cast<void>(context.expectEq("Bluetooth touch contact is active", true, decoded.contacts[0].active));
        static_cast<void>(context.expectEq("Bluetooth touch X is decoded as 12-bit", std::uint64_t{0x234}, decoded.contacts[0].position.x));
        static_cast<void>(context.expectEq("Bluetooth touch Y is decoded as 12-bit", std::uint64_t{0x56A}, decoded.contacts[0].position.y));
        static_cast<void>(context.expectEq("Bluetooth second touch contact stays inactive", false, decoded.contacts[1].active));
    }

    void testPairingAddress(TestSupport::Context &context)
    {
        const std::array report{
            static_cast<std::byte>(Protocol::kPairingInfoReportId),
            std::byte{0x01},
            std::byte{0x02},
            std::byte{0x03},
            std::byte{0x04},
            std::byte{0x05},
            std::byte{0x06}};
        std::array<char, 12> address{};
        static_cast<void>(context.expectTrue("pairing report is decoded", Protocol::decodePairingInfo(report, address)));
        static_cast<void>(context.expectEq(
            "pairing address uses canonical byte order",
            std::string_view{"060504030201"},
            std::string_view{address.data(), address.size()}));
        static_cast<void>(context.expectTrue("short pairing report is rejected", !Protocol::decodePairingInfo(std::span{report}.first(6), address)));
    }

    void testPairingReadPerConnection(TestSupport::Context &context)
    {
        DecoderInternal::DeviceState state{};
        state.connected = true;
        state.hasPairingAddress = true;
        state.pairingAddress = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B'};
        state.calibration.valid = true;
        state.calibration.axes[0].bias = 12.5;
        state.hasValues = true;
        state.hasBluetoothSequence = true;
        state.pairingInfoReadThisConnection = true;
        state.pendingFeature = DecoderInternal::FeatureReportKind::Calibration;
        state.pendingFeatureRequestId = 42;
        state.pairingInfoAttempts = 1;
        state.calibrationAttempts = 1;
        state.pairingBusyRetries = 1;
        state.calibrationBusyRetries = 1;
        state.retryAfterCapture = 99;
        state.pairingFeatureUnavailable = true;
        state.calibrationFeatureUnavailable = true;

        DecoderInternal::resetConnectionState(state);

        static_cast<void>(context.expectTrue("reconnect resets report history", !state.hasValues && !state.hasBluetoothSequence));
        static_cast<void>(context.expectTrue(
            "reconnect clears feature request state",
            state.pendingFeature == DecoderInternal::FeatureReportKind::None && state.pendingFeatureRequestId == 0));
        static_cast<void>(context.expectTrue(
            "reconnect resets feature retry state",
            state.pairingInfoAttempts == 0 && state.calibrationAttempts == 0 && state.pairingBusyRetries == 0 && state.calibrationBusyRetries == 0 &&
                state.retryAfterCapture == 0));
        static_cast<void>(context.expectTrue(
            "reconnect retries feature reports",
            !state.pairingFeatureUnavailable && !state.calibrationFeatureUnavailable && !state.pairingInfoReadThisConnection));
        static_cast<void>(context.expectTrue("reconnect retains pairing identity", state.hasPairingAddress && state.pairingAddress[11] == 'B'));
        static_cast<void>(context.expectTrue("reconnect retains calibration", state.calibration.valid && state.calibration.axes[0].bias == 12.5));

        static_cast<void>(
            context.expectTrue("cached pairing identity still requests Bluetooth connection setup", DecoderInternal::needsPairingInfoRead(state)));

        state.pairingInfoReadThisConnection = true;
        static_cast<void>(context.expectTrue("successful pairing read completes connection setup", !DecoderInternal::needsPairingInfoRead(state)));

        state.pairingInfoReadThisConnection = false;
        state.pairingFeatureUnavailable = true;
        static_cast<void>(
            context.expectTrue("unavailable pairing report is not retried indefinitely", !DecoderInternal::needsPairingInfoRead(state)));

        state.pairingFeatureUnavailable = false;
        state.pairingInfoAttempts = DecoderInternal::kMaximumFeatureAttempts;
        static_cast<void>(context.expectTrue("pairing request attempts stay bounded per connection", !DecoderInternal::needsPairingInfoRead(state)));
    }

    void testPairingGroupingRetainsKnownSources(TestSupport::Context &context)
    {
        std::vector<DecoderInternal::DeviceState> states(4);
        for(std::size_t index = 0; index < states.size(); ++index)
        {
            DecoderInternal::DeviceState &state = states[index];
            state.source.value = index + 1;
            state.hasPairingAddress = true;
            state.pairingAddress = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B'};
        }

        // Keep the earlier logical device in the group after its source disconnects.
        states[0].connected = false;
        states[0].groupSubmitted = true;
        states[1].pairingInfoReadThisConnection = true;
        states[2].pairingInfoReadThisConnection = true;
        states[3].pairingInfoReadThisConnection = true;

        static_cast<void>(
            context.expectTrue("first verified connected source leads the group", DecoderInternal::isFirstCurrentPairingSource(states, 1)));

        static_cast<void>(
            context.expectTrue("later verified source does not lead the group", !DecoderInternal::isFirstCurrentPairingSource(states, 2)));

        std::vector<Input::BackendSourceRef> groupSources{};
        bool alreadySubmitted = false;
        static_cast<void>(context.expectTrue(
            "known disconnected and connected sources form one group",
            DecoderInternal::collectPairingGroupSources(states, 1, groupSources, alreadySubmitted)));
        static_cast<void>(context.expectEq("all matching sources are retained", std::size_t{4}, groupSources.size()));
        static_cast<void>(context.expectEq("the earliest source keeps first position", std::uint64_t{1}, groupSources.front().value));
        static_cast<void>(context.expectFalse("a newly connected source requires a group proposal", alreadySubmitted));

        // Do not group another source using its cached identity before refreshing it.
        states[3].pairingInfoReadThisConnection = false;
        static_cast<void>(context.expectFalse(
            "a connected source with stale pairing data defers grouping",
            DecoderInternal::collectPairingGroupSources(states, 1, groupSources, alreadySubmitted)));
        static_cast<void>(context.expectTrue("deferred grouping clears its candidate list", groupSources.empty()));

        // Refreshing that source makes it safe to include again.
        states[3].pairingInfoReadThisConnection = true;
        static_cast<void>(context.expectTrue(
            "refreshed source rejoins the same group",
            DecoderInternal::collectPairingGroupSources(states, 1, groupSources, alreadySubmitted)));
    }

    void testPairingIdentityPreservesSubmittedGroups(TestSupport::Context &context)
    {
        DecoderInternal::DeviceState state{};
        state.pairingAddress = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B'};
        state.hasPairingAddress = true;
        state.groupSubmitted = true;

        const auto sameAddress = state.pairingAddress;
        static_cast<void>(
            context.expectFalse("same pairing identity is not treated as a change", DecoderInternal::updatePairingIdentity(state, sameAddress)));
        static_cast<void>(context.expectTrue("same pairing identity keeps its submitted group", state.groupSubmitted));

        auto newAddress = sameAddress;
        newAddress.back() = 'C';
        static_cast<void>(context.expectTrue("new pairing identity is detected", DecoderInternal::updatePairingIdentity(state, newAddress)));
        static_cast<void>(context.expectFalse("changed pairing identity can form a new group", state.groupSubmitted));
    }
} // namespace

namespace GameWIP::Test
{
    /// ------------------------------------------------------------
    /// Test runner
    /// ------------------------------------------------------------

    int runDualSenseTests(const DualSenseTestOptions &options)
    {
        const TestSupport::Types::Reporting::Options reportOptions = GameWIP::Test::Internal::RunnerHelpers::makeReportingOptions(options);
        TestSupport::Runner runner(reportOptions);

        runner.runSuite("DualSense report identification", testDeviceAndReportIdentification);
        runner.runSuite("DualSense touch control labels", testTouchControlLabels);
        runner.runSuite("DualSense gamepad state", testGamepadState);
        runner.runSuite("DualSense Bluetooth sensor and touch layout", testBluetoothSensorAndTouchLayout);
        runner.runSuite("DualSense calibration and sensors", testCalibrationAndSensorConversion);
        runner.runSuite("DualSense battery and Bluetooth sequence", testBatteryAndBluetoothSequence);
        runner.runSuite("DualSense pairing identity", testPairingAddress);
        runner.runSuite("DualSense connection setup", testPairingReadPerConnection);
        runner.runSuite("DualSense reconnect grouping", testPairingGroupingRetainsKnownSources);
        runner.runSuite("DualSense pairing identity updates", testPairingIdentityPreservesSubmittedGroups);

        const TestSupport::Types::Reporting::Summary result = runner.result();
        runner.summary(std::format("DualSense checks passed={} failed={} skipped={}", result.passed, result.failed, result.skipped));
        return GameWIP::Test::Internal::RunnerHelpers::finalizeRunner(runner);
    }
} // namespace GameWIP::Test
