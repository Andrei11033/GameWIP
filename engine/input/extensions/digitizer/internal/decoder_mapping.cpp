/// @file decoder_mapping.cpp
/// @brief Maps standardized HID usages to Digitizer fields.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include "hid/usage.h"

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

        [[nodiscard]] bool isDigitizerCollectionUsage(std::uint32_t usage) noexcept
        {
            switch(usage)
            {
            case 0x01: // Digitizer
            case 0x02: // Pen
            case 0x03: // Light Pen
            case 0x04: // Touch Screen
            case 0x05: // Touch Pad
            case 0x06: // Whiteboard
            case 0x07: // Coordinate Measuring Machine
            case 0x08: // 3D Digitizer
            case 0x09: // Stereo Plotter
            case 0x0A: // Articulated Arm
            case 0x0B: // Armature
            case 0x0C: // Multiple Point Digitizer
            case 0x0D: // Free Space Wand
            case 0x0E: // Device Configuration
            case 0x0F: // Capacitive Heat Map Digitizer
            case 0x20: // Stylus
            case 0x21: // Puck
            case 0x22: // Finger
            case 0x23: // Device Settings
            case 0x24: // Character Gesture
            case 0x39: // Tablet Function Keys
            case 0x3A: // Program Change Keys
                return true;
            default:
                return false;
            }
        }
    } // namespace

    std::optional<FieldKind> fieldKind(Types::HidControlId identity) noexcept
    {
        if(identity.usagePage == 0x0D)
        {
            switch(identity.usage)
            {
            case 0x30:
                return FieldKind::Pressure;
            case 0x31:
                return FieldKind::BarrelPressure;
            case 0x32:
                return FieldKind::InRange;
            case 0x33:
                return FieldKind::Touch;
            case 0x34:
                return FieldKind::Untouch;
            case 0x35:
                return FieldKind::Tap;
            case 0x36:
                return FieldKind::Quality;
            case 0x37:
                return FieldKind::DataValid;
            case 0x38:
                return FieldKind::TransducerIndex;
            case 0x3B:
                return FieldKind::BatteryStrength;
            case 0x3C:
                return FieldKind::Invert;
            case 0x3D:
                return FieldKind::XTilt;
            case 0x3E:
                return FieldKind::YTilt;
            case 0x3F:
                return FieldKind::Azimuth;
            case 0x40:
                return FieldKind::Altitude;
            case 0x41:
                return FieldKind::Twist;
            case 0x42:
                return FieldKind::TipSwitch;
            case 0x43:
                return FieldKind::SecondaryTipSwitch;
            case 0x44:
                return FieldKind::BarrelSwitch;
            case 0x45:
                return FieldKind::Eraser;
            case 0x46:
                return FieldKind::TabletPick;
            case 0x47:
                return FieldKind::TouchValid;
            case 0x48:
                return FieldKind::Width;
            case 0x49:
                return FieldKind::Height;
            case 0x51:
                return FieldKind::ContactIdentifier;
            case 0x52:
                return FieldKind::DeviceMode;
            case 0x53:
                return FieldKind::DeviceIdentifier;
            case 0x54:
                return FieldKind::ContactCount;
            case 0x55:
                return FieldKind::ContactCountMaximum;
            case 0x56:
                return FieldKind::ScanTime;
            case 0x57:
                return FieldKind::SurfaceSwitch;
            case 0x58:
                return FieldKind::ButtonSwitch;
            case 0x59:
                return FieldKind::PadType;
            case 0x5A:
                return FieldKind::SecondaryBarrelSwitch;
            case 0x60:
                return FieldKind::LatencyMode;
            default:
            {
                if(isDigitizerCollectionUsage(identity.usage))
                {
                    return std::nullopt;
                }
                const GameWIP::HID::UsageInfo usage = hidUsageInfo(identity);
                if(usage.name.empty() && usage.generatedPrefix.empty())
                {
                    return std::nullopt;
                }
                return FieldKind::GenericDigitizerValue;
            }
            }
        }

        if(identity.usagePage == 0x01)
        {
            if(identity.usage == 0x30)
            {
                return FieldKind::X;
            }
            if(identity.usage == 0x31)
            {
                return FieldKind::Y;
            }
        }
        else if(identity.usagePage == 0x09)
        {
            const GameWIP::HID::UsageInfo usage = hidUsageInfo(identity);
            if(identity.usage == 0 || (usage.name.empty() && usage.generatedPrefix.empty()))
            {
                return std::nullopt;
            }
            return FieldKind::DigitizerButton;
        }
        else if(identity.usagePage == 0x20 && identity.usage == 0x0494)
        {
            return FieldKind::MechanicalForce;
        }

        return std::nullopt;
    }

    bool isContactField(FieldKind kind) noexcept
    {
        switch(kind)
        {
        case FieldKind::TipSwitch:
        case FieldKind::SecondaryTipSwitch:
        case FieldKind::BarrelSwitch:
        case FieldKind::Eraser:
        case FieldKind::TabletPick:
        case FieldKind::InRange:
        case FieldKind::Touch:
        case FieldKind::Untouch:
        case FieldKind::Tap:
        case FieldKind::TouchValid:
        case FieldKind::DataValid:
        case FieldKind::Invert:
        case FieldKind::ContactIdentifier:
        case FieldKind::X:
        case FieldKind::Y:
        case FieldKind::Pressure:
        case FieldKind::BarrelPressure:
        case FieldKind::SecondaryBarrelSwitch:
        case FieldKind::Quality:
        case FieldKind::TransducerIndex:
        case FieldKind::BatteryStrength:
        case FieldKind::XTilt:
        case FieldKind::YTilt:
        case FieldKind::Azimuth:
        case FieldKind::Altitude:
        case FieldKind::Twist:
        case FieldKind::Width:
        case FieldKind::Height:
            return true;
        case FieldKind::SurfaceSwitch:
        case FieldKind::ButtonSwitch:
        case FieldKind::ContactCount:
        case FieldKind::ContactCountMaximum:
        case FieldKind::DeviceMode:
        case FieldKind::DeviceIdentifier:
        case FieldKind::PadType:
        case FieldKind::LatencyMode:
        case FieldKind::MechanicalForce:
        case FieldKind::DigitizerButton:
        case FieldKind::GenericDigitizerValue:
        case FieldKind::ScanTime:
        case FieldKind::Count:
            return false;
        }
        return false;
    }

    bool isDigitizerMarker(FieldKind kind) noexcept
    {
        switch(kind)
        {
        case FieldKind::TipSwitch:
        case FieldKind::SecondaryTipSwitch:
        case FieldKind::BarrelSwitch:
        case FieldKind::Eraser:
        case FieldKind::TabletPick:
        case FieldKind::InRange:
        case FieldKind::Touch:
        case FieldKind::Untouch:
        case FieldKind::Tap:
        case FieldKind::TouchValid:
        case FieldKind::DataValid:
        case FieldKind::Invert:
        case FieldKind::ContactIdentifier:
        case FieldKind::Pressure:
        case FieldKind::BarrelPressure:
        case FieldKind::Quality:
        case FieldKind::TransducerIndex:
        case FieldKind::BatteryStrength:
        case FieldKind::XTilt:
        case FieldKind::YTilt:
        case FieldKind::Azimuth:
        case FieldKind::Altitude:
        case FieldKind::Twist:
        case FieldKind::Width:
        case FieldKind::Height:
        case FieldKind::ContactCount:
        case FieldKind::ContactCountMaximum:
        case FieldKind::DeviceMode:
        case FieldKind::DeviceIdentifier:
        case FieldKind::PadType:
        case FieldKind::LatencyMode:
        case FieldKind::SurfaceSwitch:
        case FieldKind::ButtonSwitch:
        case FieldKind::SecondaryBarrelSwitch:
            return true;
        case FieldKind::X:
        case FieldKind::Y:
        case FieldKind::MechanicalForce:
        case FieldKind::DigitizerButton:
        case FieldKind::GenericDigitizerValue:
        case FieldKind::ScanTime:
        case FieldKind::Count:
            return false;
        }
        return false;
    }

} // namespace GameWIP::Input::Extensions::Digitizer::Internal
