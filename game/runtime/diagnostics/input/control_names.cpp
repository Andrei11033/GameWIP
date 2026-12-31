/// @file control_names.cpp
/// @brief Formats standard and HID control names.

#include "event_format.h"

#include "input/standard.h"

#include <format>
#include <string>
#include <string_view>

namespace GameWIP::Game::RuntimeDiagnostics::InputEventFormat
{
    namespace Input = GameWIP::Input;
    namespace Standard = Input::Standard;

    /// ------------------------------------------------------------
    /// Standard control names
    /// ------------------------------------------------------------

    std::string controlName(Input::Types::StandardId id)
    {
        using Domain = Input::Types::StandardDomain;
        if(const std::string_view name = Standard::controlName(id); !name.empty())
        {
            return std::string(name);
        }

        // Diagnostics recognize a few extended HID keyboard usages outside the standard baseline.
        if(id.domain == Domain::Keyboard)
        {
            if(id.code >= 0x68 && id.code <= 0x73)
            {
                return std::format("F{}", id.code - 0x68 + 13);
            }
            if(id.code == 0x64)
            {
                return "Non-US \\";
            }
            if(id.code == 0x67)
            {
                return "Numpad =";
            }
        }
        if(id.domain == Domain::Generic)
        {
            return Standard::Generic::name(id);
        }
        return {};
    }

    /// ------------------------------------------------------------
    /// HID control names
    /// ------------------------------------------------------------

    std::string controlName(const Input::Types::HidControlId &id)
    {
        if(id.usagePage == 0x07)
        {
            return controlName({Input::Types::StandardDomain::Keyboard, id.usage});
        }

        if(id.usagePage == 0x01)
        {
            switch(id.usage)
            {
            case 0x30:
                return "X axis";
            case 0x31:
                return "Y axis";
            case 0x32:
                return "Z axis";
            case 0x33:
                return "X rotation";
            case 0x34:
                return "Y rotation";
            case 0x35:
                return "Z rotation";
            case 0x36:
                return "Slider";
            case 0x37:
                return "Dial";
            case 0x38:
                return "Wheel";
            case 0x39:
                return "Hat switch";
            default:
                break;
            }
        }

        return std::format("HID {:04X}:{:04X}", id.usagePage, id.usage);
    }

    std::string controlName(const Input::Types::ControlIdentity &identity)
    {
        if(identity.standard.has_value())
        {
            if(std::string name = controlName(*identity.standard); !name.empty())
            {
                return name;
            }
        }
        if(identity.hid.has_value())
        {
            return controlName(*identity.hid);
        }
        return {};
    }

} // namespace GameWIP::Game::RuntimeDiagnostics::InputEventFormat
