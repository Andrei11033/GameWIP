/// @file decoder_output.cpp
/// @brief Builds labels and metadata for decoded Digitizer controls.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include "hid/usage.h"

#include <array>
#include <string>
#include <string_view>
#include <utility>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    namespace
    {
        [[nodiscard]] GameWIP::HID::UsageInfo hidUsageInfo(Types::HidControlId identity) noexcept
        {
            return GameWIP::HID::usageInfo({
                .page = static_cast<std::uint16_t>(identity.usagePage),
                .id = static_cast<std::uint16_t>(identity.usage),
            });
        }
    } // namespace

    std::string contactKey(ContactKey key, OutputKind output)
    {
        return "contact:" + std::to_string(key.collection) + ":" + std::to_string(key.component) + ":" +
               std::to_string(static_cast<std::uint8_t>(output));
    }

    std::string_view outputLabel(OutputKind output) noexcept
    {
        switch(output)
        {
        case OutputKind::Active:
            return "Active";
        case OutputKind::InRange:
            return "In Range";
        case OutputKind::Quality:
            return "Quality";
        case OutputKind::TouchValid:
            return "Touch Valid";
        case OutputKind::ContactIdentifier:
            return "Identifier";
        case OutputKind::Position:
            return "Position";
        case OutputKind::Pressure:
            return "Pressure";
        case OutputKind::BarrelPressure:
            return "Barrel Pressure";
        case OutputKind::SecondaryBarrelSwitch:
            return "Secondary Barrel Switch";
        case OutputKind::Touch:
            return "Touch";
        case OutputKind::Untouch:
            return "Untouch";
        case OutputKind::Tap:
            return "Tap";
        case OutputKind::DataValid:
            return "Data Valid";
        case OutputKind::TransducerIndex:
            return "Transducer Index";
        case OutputKind::BatteryStrength:
            return "Battery Strength";
        case OutputKind::Invert:
            return "Invert";
        case OutputKind::SecondaryTipSwitch:
            return "Secondary Tip Switch";
        case OutputKind::BarrelSwitch:
            return "Barrel Switch";
        case OutputKind::Eraser:
            return "Eraser";
        case OutputKind::TabletPick:
            return "Tablet Pick";
        case OutputKind::XTilt:
            return "X Tilt";
        case OutputKind::YTilt:
            return "Y Tilt";
        case OutputKind::Azimuth:
            return "Azimuth";
        case OutputKind::Altitude:
            return "Altitude";
        case OutputKind::Twist:
            return "Twist";
        case OutputKind::Width:
            return "Width";
        case OutputKind::Height:
            return "Height";
        case OutputKind::Count:
            break;
        }
        return {};
    }

    std::string contactName(std::uint32_t displayIndex, OutputKind output)
    {
        std::string name = "Contact " + std::to_string(displayIndex) + " ";
        name.append(outputLabel(output));
        return name;
    }

    std::string sourceOutputKey(Types::HidControlId identity)
    {
        return "report:" + std::to_string(identity.usagePage) + ":" + std::to_string(identity.usage) + ":" +
               std::to_string(identity.collection) + ":" + std::to_string(identity.reportId) + ":" + std::to_string(identity.component);
    }

    std::string sourceOutputLabel(SourceOutputKind output, Types::HidControlId identity)
    {
        switch(output)
        {
        case SourceOutputKind::ContactCount:
            return "Contact Count";
        case SourceOutputKind::ContactCountMaximum:
            return "Contact Count Maximum";
        case SourceOutputKind::ScanTime:
            return "Scan Time";
        case SourceOutputKind::DeviceMode:
            return "Device Mode";
        case SourceOutputKind::DeviceIdentifier:
            return "Device Identifier";
        case SourceOutputKind::PadType:
            return "Pad Type";
        case SourceOutputKind::LatencyMode:
            return "Latency Mode";
        case SourceOutputKind::MechanicalForce:
            return "Mechanical Force";
        case SourceOutputKind::SurfaceSwitch:
            return "Surface Switch";
        case SourceOutputKind::ButtonSwitch:
            return "Button Switch";
        case SourceOutputKind::DigitizerButton:
            return "Button " + std::to_string(identity.usage);
        case SourceOutputKind::DigitizerUsage:
        {
            const GameWIP::HID::UsageInfo usage = hidUsageInfo(identity);
            if(!usage.name.empty())
            {
                return std::string{usage.name};
            }
            if(!usage.generatedPrefix.empty())
            {
                return std::string{usage.generatedPrefix} + " " + std::to_string(identity.usage);
            }
            return "Digitizer usage " + std::to_string(identity.usage);
        }
        case SourceOutputKind::Count:
            break;
        }
        return {};
    }

    bool hasDiscreteSourceValue(SourceOutputKind kind, Types::HidControlId identity) noexcept
    {
        switch(kind)
        {
        case SourceOutputKind::ContactCount:
        case SourceOutputKind::ContactCountMaximum:
        case SourceOutputKind::ScanTime:
        case SourceOutputKind::DeviceMode:
        case SourceOutputKind::DeviceIdentifier:
        case SourceOutputKind::PadType:
        case SourceOutputKind::LatencyMode:
        case SourceOutputKind::SurfaceSwitch:
        case SourceOutputKind::ButtonSwitch:
        case SourceOutputKind::DigitizerButton:
            return true;
        case SourceOutputKind::DigitizerUsage:
            switch(identity.usage)
            {
            case 0x5B: // Transducer Serial Number
            case 0x5C: // Preferred Color
            case 0x5D: // Preferred Color Locked
            case 0x5F: // Preferred Line Width Locked
            case 0x62: // Character Gesture Data Length
            case 0x63: // Character Gesture Data
            case 0x64: // Character Gesture Data Encoding
            case 0x65:
            case 0x66:
            case 0x67:
            case 0x68:
            case 0x69:
            case 0x6A: // Heat Map Protocol Vendor ID
            case 0x6B: // Heat Map Protocol Version
            case 0x6C: // Heat Map Frame Data
            case 0x6D: // Gesture Character Enable
            case 0x6E: // Transducer Serial Number Part 2
            case 0x6F: // No Preferred Color
            case 0x70: // Preferred Line Style
            case 0x71:
            case 0x72:
            case 0x73:
            case 0x74:
            case 0x75:
            case 0x76:
            case 0x77:
            case 0x80:
            case 0x81: // Diagnostic/Error values
            case 0x82:
            case 0x83:
            case 0x84:
            case 0x85:
            case 0x90: // Transducer Software Info
            case 0x91: // Transducer Vendor ID
            case 0x92:
            case 0x93: // Device Supported Protocols
            case 0x94:
            case 0x95: // Protocol identifiers
            case 0x96:
            case 0x97:
            case 0x98:
            case 0xA0: // Supported report rates
            case 0xA1: // Report rate
            case 0xA2: // Transducer connected
            case 0xA3:
            case 0xA4:
            case 0xA5: // Transducer switches
            case 0xA6:
                return true;
            default:
                return false;
            }
        case SourceOutputKind::MechanicalForce:
        case SourceOutputKind::Count:
            return false;
        }
        return false;
    }

    std::vector<Types::ComponentInfo> outputComponents(
        const FieldState &field,
        bool preserveDiscreteValue,
        std::optional<Types::Unit> unitOverride)
    {
        std::vector<Types::ComponentInfo> components(field.components.begin(), field.components.end());
        if(components.empty() && field.valueKind != Types::ValueKind::None && field.valueKind != Types::ValueKind::Boolean)
        {
            std::size_t count = 1;
            std::array<std::string_view, 4> names{"Value", "Y", "Z", "W"};
            Types::NumericStorage storage = Types::NumericStorage::Unknown;
            switch(field.valueKind)
            {
            case Types::ValueKind::SignedInteger:
                storage = Types::NumericStorage::Signed64;
                break;
            case Types::ValueKind::UnsignedInteger:
                storage = Types::NumericStorage::Unsigned64;
                break;
            case Types::ValueKind::Float32:
                storage = Types::NumericStorage::Float32;
                break;
            case Types::ValueKind::Float64:
                storage = Types::NumericStorage::Float64;
                break;
            case Types::ValueKind::Vector2I64:
            case Types::ValueKind::Vector3I64:
                storage = Types::NumericStorage::Signed64;
                count = field.valueKind == Types::ValueKind::Vector2I64 ? 2 : 3;
                names = {"X", "Y", "Z", "W"};
                break;
            case Types::ValueKind::Vector2U64:
            case Types::ValueKind::Vector3U64:
                storage = Types::NumericStorage::Unsigned64;
                count = field.valueKind == Types::ValueKind::Vector2U64 ? 2 : 3;
                names = {"X", "Y", "Z", "W"};
                break;
            case Types::ValueKind::Vector2F32:
            case Types::ValueKind::Vector3F32:
                storage = Types::NumericStorage::Float32;
                count = field.valueKind == Types::ValueKind::Vector2F32 ? 2 : 3;
                names = {"X", "Y", "Z", "W"};
                break;
            case Types::ValueKind::Vector2F64:
            case Types::ValueKind::Vector3F64:
                storage = Types::NumericStorage::Float64;
                count = field.valueKind == Types::ValueKind::Vector2F64 ? 2 : 3;
                names = {"X", "Y", "Z", "W"};
                break;
            case Types::ValueKind::QuaternionF32:
                storage = Types::NumericStorage::Float32;
                count = 4;
                names = {"X", "Y", "Z", "W"};
                break;
            case Types::ValueKind::QuaternionF64:
                storage = Types::NumericStorage::Float64;
                count = 4;
                names = {"X", "Y", "Z", "W"};
                break;
            case Types::ValueKind::None:
            case Types::ValueKind::Boolean:
            case Types::ValueKind::Spatial:
                count = 0;
                break;
            }

            for(std::size_t index = 0; index < count; ++index)
            {
                Types::ComponentInfo component{};
                component.index = static_cast<std::uint8_t>(index);
                component.name.assign(names[index]);
                component.numeric.nativeStorage = storage;
                components.push_back(std::move(component));
            }
        }

        for(Types::ComponentInfo &component : components)
        {
            if(preserveDiscreteValue)
            {
                component.numeric.normalization = Types::NormalizationMode::None;
                component.numeric.neutral.reset();
            }
            if(unitOverride.has_value())
            {
                component.numeric.unit = *unitOverride;
                component.numeric.unitExponent = 0;
            }
        }
        return components;
    }
} // namespace GameWIP::Input::Extensions::Digitizer::Internal
