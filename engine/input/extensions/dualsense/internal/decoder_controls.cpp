/// @file decoder_controls.cpp
/// @brief Publishes decoded DualSense controls and values.
#include "input/extensions/dualsense/internal/decoder_impl.h"

#include "input/standard.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace GameWIP::Input::Extensions::DualSense::Internal
{
    namespace
    {
        struct ButtonDefinition
        {
            Protocol::ReportButton button{};
            std::string_view key{};
            std::string_view name{};
            std::optional<Types::StandardId> standard{};
            bool edgeOnly = false;
        };

        constexpr std::array kButtons{
            ButtonDefinition{Protocol::ReportButton::South, "gamepad.button.south", "South", Standard::Gamepad::South},
            ButtonDefinition{Protocol::ReportButton::East, "gamepad.button.east", "East", Standard::Gamepad::East},
            ButtonDefinition{Protocol::ReportButton::West, "gamepad.button.west", "West", Standard::Gamepad::West},
            ButtonDefinition{Protocol::ReportButton::North, "gamepad.button.north", "North", Standard::Gamepad::North},
            ButtonDefinition{Protocol::ReportButton::DpadUp, "gamepad.dpad.up", "D-pad up", Standard::Gamepad::DpadUp},
            ButtonDefinition{Protocol::ReportButton::DpadRight, "gamepad.dpad.right", "D-pad right", Standard::Gamepad::DpadRight},
            ButtonDefinition{Protocol::ReportButton::DpadDown, "gamepad.dpad.down", "D-pad down", Standard::Gamepad::DpadDown},
            ButtonDefinition{Protocol::ReportButton::DpadLeft, "gamepad.dpad.left", "D-pad left", Standard::Gamepad::DpadLeft},
            ButtonDefinition{Protocol::ReportButton::LeftShoulder, "gamepad.button.left_shoulder", "Left shoulder", Standard::Gamepad::LeftShoulder},
            ButtonDefinition{
                Protocol::ReportButton::RightShoulder,
                "gamepad.button.right_shoulder",
                "Right shoulder",
                Standard::Gamepad::RightShoulder},
            ButtonDefinition{Protocol::ReportButton::LeftTriggerButton, "gamepad.trigger.left.button", "Left trigger button"},
            ButtonDefinition{Protocol::ReportButton::RightTriggerButton, "gamepad.trigger.right.button", "Right trigger button"},
            ButtonDefinition{Protocol::ReportButton::Capture, "gamepad.button.capture", "Capture", Standard::Gamepad::Capture},
            ButtonDefinition{Protocol::ReportButton::Start, "gamepad.button.start", "Start", Standard::Gamepad::Start},
            ButtonDefinition{Protocol::ReportButton::LeftStick, "gamepad.button.left_stick", "Left stick button", Standard::Gamepad::LeftStickButton},
            ButtonDefinition{
                Protocol::ReportButton::RightStick,
                "gamepad.button.right_stick",
                "Right stick button",
                Standard::Gamepad::RightStickButton},
            ButtonDefinition{Protocol::ReportButton::Guide, "gamepad.button.guide", "Guide", Standard::Gamepad::Guide},
            ButtonDefinition{Protocol::ReportButton::Touchpad, "gamepad.button.touchpad", "Touchpad button", Standard::Gamepad::Touchpad},
            ButtonDefinition{Protocol::ReportButton::Mute, "gamepad.button.mute", "Mute", Standard::Gamepad::Mute},
            ButtonDefinition{Protocol::ReportButton::LeftPaddle, "gamepad.paddle.left", "Left paddle", Standard::Gamepad::LeftPaddle, true},
            ButtonDefinition{Protocol::ReportButton::RightPaddle, "gamepad.paddle.right", "Right paddle", Standard::Gamepad::RightPaddle, true},
            ButtonDefinition{Protocol::ReportButton::Function1, "gamepad.function.1", "Function button 1", {}, true},
            ButtonDefinition{Protocol::ReportButton::Function2, "gamepad.function.2", "Function button 2", {}, true},
        };

        constexpr std::string_view kLeftStickKey = "gamepad.stick.left";
        constexpr std::string_view kRightStickKey = "gamepad.stick.right";
        constexpr std::string_view kLeftTriggerKey = "gamepad.trigger.left";
        constexpr std::string_view kRightTriggerKey = "gamepad.trigger.right";
        constexpr std::string_view kAccelerationKey = "sensor.acceleration";
        constexpr std::string_view kAngularVelocityKey = "sensor.angular_velocity";
        constexpr std::string_view kBatteryLevelKey = "battery.level";
        constexpr std::string_view kBatteryCapacityKey = "battery.capacity";
        constexpr std::string_view kBatteryStatusKey = "battery.status";
        constexpr std::string_view kHeadphoneConnectedKey = "audio.headphones.connected";
        constexpr std::string_view kMicrophoneConnectedKey = "audio.microphone.connected";
        constexpr std::string_view kMicrophoneMutedKey = "audio.microphone.muted";
        constexpr std::array<std::string_view, 2> kTouchActiveKeys{"touchpad.contact.0.active", "touchpad.contact.1.active"};
        constexpr std::array<std::string_view, 2> kTouchIdentifierKeys{"touchpad.contact.0.identifier", "touchpad.contact.1.identifier"};
        constexpr std::array<std::string_view, 2> kTouchPositionKeys{"touchpad.contact.0.position", "touchpad.contact.1.position"};

        [[nodiscard]] Types::ComponentInfo component(std::uint8_t index, std::string_view name, Types::NumericStorage storage, Types::Unit unit)
        {
            return {
                .index = index,
                .name = std::string{name},
                .numeric =
                    {
                        .nativeStorage = storage,
                        .unit = unit,
                    },
            };
        }

        [[nodiscard]] Types::ComponentInfo rangedComponent(
            std::uint8_t index,
            std::string_view name,
            Types::NumericStorage storage,
            Types::Scalar minimum,
            Types::Scalar maximum,
            Types::Unit unit,
            std::optional<Types::Scalar> neutral = {})
        {
            Types::ComponentInfo value = component(index, name, storage, unit);
            value.numeric.minimum = std::move(minimum);
            value.numeric.maximum = std::move(maximum);
            value.numeric.neutral = std::move(neutral);
            return value;
        }

        [[nodiscard]] Types::ControlIdentity identity(std::optional<Types::StandardId> standard) noexcept
        {
            return standard.has_value() ? Types::ControlIdentity{.standard = standard} : Types::ControlIdentity{};
        }

        [[nodiscard]] std::size_t buttonIndex(Protocol::ReportButton button) noexcept
        {
            return static_cast<std::size_t>(button);
        }

        [[nodiscard]] ElementDescriptorView descriptor(
            std::string_view name,
            Types::ControlIdentity controlIdentity,
            Types::ValueKind kind,
            std::span<const Types::ComponentInfo> components = {}) noexcept
        {
            return {
                .name = name,
                .identity = controlIdentity,
                .kind = kind,
                .reporting = Types::ReportingMode::Absolute,
                .components = components,
                .provenance = Types::ValueProvenance::NativeDecoded,
            };
        }

        template <typename T>
        [[nodiscard]] OperationResult reportIfChanged(
            BackendSourceRef source,
            std::string_view key,
            const T &value,
            const T &previous,
            bool initial,
            Types::Timestamp timestamp,
            DecoderWriter &writer)
        {
            if(!initial && value == previous)
            {
                return OperationResult::success();
            }

            return writer.report(source, key, Types::Value{value}, timestamp);
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Decoded control lifecycle
    /// ------------------------------------------------------------

    OperationResult DualSenseDecoder::addElements(DeviceState &state, DecoderWriter &writer)
    {
        const std::array stickComponents{
            rangedComponent(
                0,
                "X",
                Types::NumericStorage::Float32,
                Types::Scalar{-1.0F},
                Types::Scalar{1.0F},
                Types::Unit::NormalizedByBackend,
                Types::Scalar{0.0F}),
            rangedComponent(
                1,
                "Y",
                Types::NumericStorage::Float32,
                Types::Scalar{-1.0F},
                Types::Scalar{1.0F},
                Types::Unit::NormalizedByBackend,
                Types::Scalar{0.0F})};
        const std::array triggerComponents{
            rangedComponent(0, "Value", Types::NumericStorage::Float32, Types::Scalar{0.0F}, Types::Scalar{1.0F}, Types::Unit::NormalizedByBackend)};
        const std::array accelerationComponents{
            component(0, "X", Types::NumericStorage::Float32, Types::Unit::MetrePerSecondSquared),
            component(1, "Y", Types::NumericStorage::Float32, Types::Unit::MetrePerSecondSquared),
            component(2, "Z", Types::NumericStorage::Float32, Types::Unit::MetrePerSecondSquared)};
        const std::array angularVelocityComponents{
            component(0, "X", Types::NumericStorage::Float32, Types::Unit::RadianPerSecond),
            component(1, "Y", Types::NumericStorage::Float32, Types::Unit::RadianPerSecond),
            component(2, "Z", Types::NumericStorage::Float32, Types::Unit::RadianPerSecond)};
        const std::array batteryLevelComponents{rangedComponent(
            0,
            "Percent",
            Types::NumericStorage::Unsigned8,
            Types::Scalar{std::uint64_t{0}},
            Types::Scalar{std::uint64_t{100}},
            Types::Unit::Percent)};
        const std::array batteryCodeComponents{rangedComponent(
            0,
            "Code",
            Types::NumericStorage::Unsigned8,
            Types::Scalar{std::uint64_t{0}},
            Types::Scalar{std::uint64_t{15}},
            Types::Unit::Count)};
        const std::array touchPositionComponents{
            rangedComponent(
                0,
                "X",
                Types::NumericStorage::Unsigned16,
                Types::Scalar{std::uint64_t{0}},
                Types::Scalar{std::uint64_t{1919}},
                Types::Unit::Pixel),
            rangedComponent(
                1,
                "Y",
                Types::NumericStorage::Unsigned16,
                Types::Scalar{std::uint64_t{0}},
                Types::Scalar{std::uint64_t{1079}},
                Types::Unit::Pixel)};
        const std::array touchIdentifierComponents{rangedComponent(
            0,
            "Identifier",
            Types::NumericStorage::Unsigned8,
            Types::Scalar{std::uint64_t{0}},
            Types::Scalar{std::uint64_t{127}},
            Types::Unit::Count)};

        const auto add = [&state, &writer](std::string_view key, const ElementDescriptorView &element) -> OperationResult
        {
            ElementDescriptorView sharedElement = element;
            sharedElement.persistentKey = key;
            return writer.addElement(state.source, key, sharedElement);
        };

        // Add normalized gamepad axes and triggers.
        if(auto result =
               add(kLeftStickKey,
                   descriptor("Left stick", {.standard = Standard::Gamepad::LeftStick}, Types::ValueKind::Vector2F32, stickComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result =
               add(kRightStickKey,
                   descriptor("Right stick", {.standard = Standard::Gamepad::RightStick}, Types::ValueKind::Vector2F32, stickComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result =
               add(kLeftTriggerKey,
                   descriptor("Left trigger", {.standard = Standard::Gamepad::LeftTrigger}, Types::ValueKind::Float32, triggerComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result =
               add(kRightTriggerKey,
                   descriptor("Right trigger", {.standard = Standard::Gamepad::RightTrigger}, Types::ValueKind::Float32, triggerComponents));
           !result.ok())
        {
            return result;
        }
        // Add standard and Edge-only buttons.
        for(const ButtonDefinition &button : kButtons)
        {
            if(button.edgeOnly && !state.edge)
            {
                continue;
            }

            if(auto result = add(button.key, descriptor(button.name, identity(button.standard), Types::ValueKind::Boolean)); !result.ok())
            {
                return result;
            }
        }

        // Add motion, battery, headset, and touchpad values.
        if(auto result =
               add(kAccelerationKey,
                   descriptor("Acceleration", {.standard = Standard::Sensor::Acceleration}, Types::ValueKind::Vector3F32, accelerationComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result =
               add(kAngularVelocityKey,
                   descriptor(
                       "Angular velocity",
                       {.standard = Standard::Sensor::AngularVelocity},
                       Types::ValueKind::Vector3F32,
                       angularVelocityComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result = add(kBatteryLevelKey, descriptor("Battery level", {}, Types::ValueKind::UnsignedInteger, batteryLevelComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result = add(kBatteryCapacityKey, descriptor("Battery capacity", {}, Types::ValueKind::UnsignedInteger, batteryCodeComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result = add(kBatteryStatusKey, descriptor("Battery status", {}, Types::ValueKind::UnsignedInteger, batteryCodeComponents));
           !result.ok())
        {
            return result;
        }
        if(auto result = add(kHeadphoneConnectedKey, descriptor("Headphones connected", {}, Types::ValueKind::Boolean)); !result.ok())
        {
            return result;
        }
        if(auto result = add(kMicrophoneConnectedKey, descriptor("Microphone connected", {}, Types::ValueKind::Boolean)); !result.ok())
        {
            return result;
        }
        if(auto result = add(kMicrophoneMutedKey, descriptor("Microphone muted", {}, Types::ValueKind::Boolean)); !result.ok())
        {
            return result;
        }

        // Keep both touch slots stable and report their current state.
        for(std::size_t contact = 0; contact < kTouchActiveKeys.size(); ++contact)
        {
            if(auto result = add(kTouchActiveKeys[contact], descriptor("Touch contact active", {}, Types::ValueKind::Boolean)); !result.ok())
            {
                return result;
            }
            if(auto result =
                   add(kTouchIdentifierKeys[contact],
                       descriptor("Touch contact identifier", {}, Types::ValueKind::UnsignedInteger, touchIdentifierComponents));
               !result.ok())
            {
                return result;
            }
            if(auto result =
                   add(kTouchPositionKeys[contact], descriptor("Touch contact position", {}, Types::ValueKind::Vector2U64, touchPositionComponents));
               !result.ok())
            {
                return result;
            }
        }

        state.elementsRegistered = true;
        return OperationResult::success();
    }

    OperationResult DualSenseDecoder::removeElements(DeviceState &state, DecoderWriter &writer)
    {
        if(!state.elementsRegistered)
        {
            return OperationResult::success();
        }

        const auto remove = [&state, &writer](std::string_view key) -> OperationResult
        {
            return writer.removeElement(state.source, key);
        };

        // Remove the same gamepad controls added for this model.
        for(const std::string_view key : {kLeftStickKey, kRightStickKey, kLeftTriggerKey, kRightTriggerKey})
        {
            if(auto result = remove(key); !result.ok())
            {
                return result;
            }
        }
        for(const ButtonDefinition &button : kButtons)
        {
            if(button.edgeOnly && !state.edge)
            {
                continue;
            }

            if(auto result = remove(button.key); !result.ok())
            {
                return result;
            }
        }

        // Remove motion, battery, headset, and touchpad controls.
        for(const std::string_view key :
            {kAccelerationKey,
             kAngularVelocityKey,
             kBatteryLevelKey,
             kBatteryCapacityKey,
             kBatteryStatusKey,
             kHeadphoneConnectedKey,
             kMicrophoneConnectedKey,
             kMicrophoneMutedKey})
        {
            if(auto result = remove(key); !result.ok())
            {
                return result;
            }
        }
        for(std::size_t contact = 0; contact < kTouchActiveKeys.size(); ++contact)
        {
            for(const std::string_view key : {kTouchActiveKeys[contact], kTouchIdentifierKeys[contact], kTouchPositionKeys[contact]})
            {
                if(auto result = remove(key); !result.ok())
                {
                    return result;
                }
            }
        }

        state.elementsRegistered = false;
        state.hasValues = false;
        state.hasBluetoothSequence = false;
        return OperationResult::success();
    }

    /// ------------------------------------------------------------
    /// Decoded value reporting
    /// ------------------------------------------------------------

    OperationResult DualSenseDecoder::reportValues(
        DeviceState &state,
        const Protocol::DecodedState &values,
        Types::Timestamp timestamp,
        DecoderWriter &writer)
    {
        const bool initial = !state.hasValues;
        const Protocol::DecodedState &previous = state.lastValues;

        // Report continuous gamepad controls.
        if(auto result =
               reportIfChanged(state.source, kLeftStickKey, values.gamepad.leftStick, previous.gamepad.leftStick, initial, timestamp, writer);
           !result.ok())
        {
            return result;
        }
        if(auto result =
               reportIfChanged(state.source, kRightStickKey, values.gamepad.rightStick, previous.gamepad.rightStick, initial, timestamp, writer);
           !result.ok())
        {
            return result;
        }
        if(auto result =
               reportIfChanged(state.source, kLeftTriggerKey, values.gamepad.leftTrigger, previous.gamepad.leftTrigger, initial, timestamp, writer);
           !result.ok())
        {
            return result;
        }
        if(auto result = reportIfChanged(
               state.source,
               kRightTriggerKey,
               values.gamepad.rightTrigger,
               previous.gamepad.rightTrigger,
               initial,
               timestamp,
               writer);
           !result.ok())
        {
            return result;
        }

        // Report button edges and Edge controls.
        for(const ButtonDefinition &button : kButtons)
        {
            if(button.edgeOnly && !state.edge)
            {
                continue;
            }

            const std::size_t index = buttonIndex(button.button);
            if(auto result = reportIfChanged(
                   state.source,
                   button.key,
                   values.gamepad.buttons[index],
                   previous.gamepad.buttons[index],
                   initial,
                   timestamp,
                   writer);
               !result.ok())
            {
                return result;
            }
        }

        // Report motion and status changes.
        if(auto result = reportIfChanged(state.source, kAccelerationKey, values.acceleration, previous.acceleration, initial, timestamp, writer);
           !result.ok())
        {
            return result;
        }
        if(auto result =
               reportIfChanged(state.source, kAngularVelocityKey, values.angularVelocity, previous.angularVelocity, initial, timestamp, writer);
           !result.ok())
        {
            return result;
        }
        if(auto result = reportIfChanged(
               state.source,
               kBatteryLevelKey,
               static_cast<std::uint64_t>(values.batteryLevelPercent),
               static_cast<std::uint64_t>(previous.batteryLevelPercent),
               initial,
               timestamp,
               writer);
           !result.ok())
        {
            return result;
        }
        if(auto result = reportIfChanged(
               state.source,
               kBatteryCapacityKey,
               static_cast<std::uint64_t>(values.batteryCapacity),
               static_cast<std::uint64_t>(previous.batteryCapacity),
               initial,
               timestamp,
               writer);
           !result.ok())
        {
            return result;
        }
        if(auto result = reportIfChanged(
               state.source,
               kBatteryStatusKey,
               static_cast<std::uint64_t>(values.batteryStatus),
               static_cast<std::uint64_t>(previous.batteryStatus),
               initial,
               timestamp,
               writer);
           !result.ok())
        {
            return result;
        }
        if(auto result = reportIfChanged(
               state.source,
               kHeadphoneConnectedKey,
               values.headphoneConnected,
               previous.headphoneConnected,
               initial,
               timestamp,
               writer);
           !result.ok())
        {
            return result;
        }
        if(auto result = reportIfChanged(
               state.source,
               kMicrophoneConnectedKey,
               values.microphoneConnected,
               previous.microphoneConnected,
               initial,
               timestamp,
               writer);
           !result.ok())
        {
            return result;
        }
        if(auto result =
               reportIfChanged(state.source, kMicrophoneMutedKey, values.microphoneMuted, previous.microphoneMuted, initial, timestamp, writer);
           !result.ok())
        {
            return result;
        }

        // Preserve touch contact identity and position.
        for(std::size_t contact = 0; contact < values.contacts.size(); ++contact)
        {
            if(auto result = reportIfChanged(
                   state.source,
                   kTouchActiveKeys[contact],
                   values.contacts[contact].active,
                   previous.contacts[contact].active,
                   initial,
                   timestamp,
                   writer);
               !result.ok())
            {
                return result;
            }
            if(auto result = reportIfChanged(
                   state.source,
                   kTouchIdentifierKeys[contact],
                   static_cast<std::uint64_t>(values.contacts[contact].identifier),
                   static_cast<std::uint64_t>(previous.contacts[contact].identifier),
                   initial,
                   timestamp,
                   writer);
               !result.ok())
            {
                return result;
            }
            if(auto result = reportIfChanged(
                   state.source,
                   kTouchPositionKeys[contact],
                   values.contacts[contact].position,
                   previous.contacts[contact].position,
                   initial,
                   timestamp,
                   writer);
               !result.ok())
            {
                return result;
            }
        }

        state.lastValues = values;
        state.hasValues = true;
        return OperationResult::success();
    }

    /// ------------------------------------------------------------
    /// Raw report decoding
    /// ------------------------------------------------------------

    OperationResult DualSenseDecoder::processReports(std::span<const RawReportView> reports, DecoderWriter &writer)
    {
        for(const RawReportView &report : reports)
        {
            const std::size_t index = findState(states_, report.source);
            if(index == states_.size() || !states_[index].connected)
            {
                continue;
            }

            DeviceState &state = states_[index];
            Protocol::StatePacketView packet{};
            if(!Protocol::statePacket(report.bytes, packet))
            {
                continue;
            }

            // Take ownership only after a valid full report confirms decoding.
            state.ownsControls = true;
            if(!state.elementsRegistered)
            {
                if(auto result = addElements(state, writer); !result.ok())
                {
                    return result;
                }
            }

            const Protocol::DecodedState values = Protocol::decodeState(report.bytes, packet, state.calibration);
            if(packet.bluetooth)
            {
                const std::uint8_t sequence = static_cast<std::uint8_t>(values.sequenceNumber >> 4U);
                if(state.hasBluetoothSequence && sequence != static_cast<std::uint8_t>((state.lastBluetoothSequence + 1U) & 0x0FU) &&
                   sequence != state.lastBluetoothSequence)
                {
                    if(auto result = writer.markDiscontinuity(); !result.ok())
                    {
                        return result;
                    }
                }
                state.lastBluetoothSequence = sequence;
                state.hasBluetoothSequence = true;
            }

            if(auto result = reportValues(state, values, report.timestamp, writer); !result.ok())
            {
                return result;
            }
        }

        return OperationResult::success();
    }
} // namespace GameWIP::Input::Extensions::DualSense::Internal
