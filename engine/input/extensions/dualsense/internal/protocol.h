/// @file protocol.h
/// @brief DualSense report identifiers and decoded protocol values.
#pragma once

#include "input/decoder.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace GameWIP::Input::Extensions::DualSense::Internal::Protocol
{
    /// ------------------------------------------------------------
    /// Report identifiers
    /// ------------------------------------------------------------

    inline constexpr std::uint8_t kStateReportId = 0x01;
    inline constexpr std::uint8_t kBluetoothStateReportId = 0x31;
    inline constexpr std::uint8_t kCalibrationReportId = 0x05;
    inline constexpr std::uint8_t kPairingInfoReportId = 0x09;

    /// ------------------------------------------------------------
    /// Decoded protocol values
    /// ------------------------------------------------------------

    struct StatePacketView
    {
        std::size_t stateOffset = 0;
        bool bluetooth = false;
    };

    struct AxisCalibration
    {
        double bias = 0.0;
        double sensitivity = 0.0;
    };

    struct SensorCalibration
    {
        // Per-axis calibration
        std::array<AxisCalibration, 6> axes{};

        // Calibration status
        bool valid = false;
    };

    struct TouchContact
    {
        // Contact state
        bool active = false;
        std::uint8_t identifier = 0;

        // Touchpad coordinates in pixels
        Types::Vector2U64 position{};
    };

    enum class ReportButton : std::uint8_t
    {
        South,
        East,
        West,
        North,
        DpadUp,
        DpadRight,
        DpadDown,
        DpadLeft,
        LeftShoulder,
        RightShoulder,
        LeftTriggerButton,
        RightTriggerButton,
        Capture,
        Start,
        LeftStick,
        RightStick,
        Guide,
        Touchpad,
        Mute,
        LeftPaddle,
        RightPaddle,
        Function1,
        Function2,
        Count
    };

    inline constexpr std::size_t kReportButtonCount = static_cast<std::size_t>(ReportButton::Count);

    struct GamepadState
    {
        // Normalized controls
        Types::Vector2F32 leftStick{};
        Types::Vector2F32 rightStick{};
        float leftTrigger = 0.0F;
        float rightTrigger = 0.0F;

        // Button states indexed by ReportButton
        std::array<bool, kReportButtonCount> buttons{};

        // Unnormalized hat value, including protocol-defined null states
        std::uint8_t dpadHat = 8;
    };

    struct DecodedState
    {
        // Gamepad controls
        GamepadState gamepad{};

        // Motion values
        Types::Vector3F32 acceleration{};
        Types::Vector3F32 angularVelocity{};
        std::uint32_t sensorTimestamp = 0;

        // Battery and connection status
        std::uint8_t sequenceNumber = 0;
        std::uint8_t batteryLevelPercent = 0;
        std::uint8_t batteryCapacity = 0;
        std::uint8_t batteryStatus = 0;
        bool headphoneConnected = false;
        bool microphoneConnected = false;
        bool microphoneMuted = false;

        // Touchpad values
        std::array<TouchContact, 2> contacts{};
    };

    /// ------------------------------------------------------------
    /// Report decoding
    /// ------------------------------------------------------------

    /// @brief Matches the supported DualSense USB product IDs.
    [[nodiscard]] bool isDualSense(const SourceDescriptorView &descriptor) noexcept;

    /// @brief Reports whether a descriptor identifies a DualSense Edge.
    [[nodiscard]] bool isDualSenseEdge(const SourceDescriptorView &descriptor) noexcept;

    /// @brief Validates and identifies a full USB or Bluetooth state report.
    [[nodiscard]] bool statePacket(std::span<const std::byte> report, StatePacketView &packet) noexcept;

    /// @brief Identifies the short Bluetooth report that precedes full reports.
    [[nodiscard]] bool simpleBluetoothState(std::span<const std::byte> report) noexcept;

    /// @brief Decodes the calibration Feature report without changing output on failure.
    [[nodiscard]] bool decodeCalibration(std::span<const std::byte> report, SensorCalibration &calibration) noexcept;

    /// @brief Decodes pairing information into a stable, uppercase address key.
    [[nodiscard]] bool decodePairingInfo(std::span<const std::byte> report, std::array<char, 12> &address) noexcept;

    /// @brief Converts a validated state report to portable values.
    [[nodiscard]] DecodedState decodeState(
        std::span<const std::byte> report,
        const StatePacketView &packet,
        const SensorCalibration &calibration) noexcept;
} // namespace GameWIP::Input::Extensions::DualSense::Internal::Protocol
