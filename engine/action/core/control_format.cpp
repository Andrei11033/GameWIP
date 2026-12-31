/// @file control_format.cpp
/// @brief Formats Action control selectors for display.

#include "action/action.h"

#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>

namespace GameWIP::Action
{
    namespace
    {
        [[nodiscard]] std::string standardControlName(Input::Types::StandardId id)
        {
            using Domain = Input::Types::StandardDomain;
            const std::string_view shared = Input::Standard::controlName(id);

            if(id.domain == Domain::Keyboard)
            {
                if(id.code >= 0x59 && id.code <= 0x61)
                {
                    return std::format("Keypad {}", id.code - 0x59 + 1);
                }

                // Action uses word labels for punctuation and keypad keys.
                switch(id.code)
                {
                case 0x2D:
                    return "Minus";
                case 0x2E:
                    return "Equals";
                case 0x2F:
                    return "Left Bracket";
                case 0x30:
                    return "Right Bracket";
                case 0x31:
                    return "Backslash";
                case 0x33:
                    return "Semicolon";
                case 0x34:
                    return "Apostrophe";
                case 0x35:
                    return "Grave";
                case 0x36:
                    return "Comma";
                case 0x37:
                    return "Period";
                case 0x38:
                    return "Slash";
                case 0x54:
                    return "Keypad Slash";
                case 0x55:
                    return "Keypad Asterisk";
                case 0x56:
                    return "Keypad Minus";
                case 0x57:
                    return "Keypad Plus";
                case 0x58:
                    return "Keypad Enter";
                case 0x62:
                    return "Keypad 0";
                case 0x63:
                    return "Keypad Period";
                case 0x65:
                    return "Menu";
                default:
                    return shared.empty() ? std::format("Key 0x{:02X}", id.code) : std::string(shared);
                }
            }

            if(id.domain == Domain::Mouse)
            {
                if(id.code >= 0x08 && id.code <= 0x12)
                {
                    return std::format("Mouse Button {}", id.code - 2);
                }
                return shared.empty() ? std::format("Mouse 0x{:X}", id.code) : std::format("Mouse {}", shared);
            }

            if(id.domain == Domain::Gamepad)
            {
                if(id == Input::Standard::Gamepad::Miscellaneous)
                {
                    return "Gamepad Miscellaneous Button";
                }
                return shared.empty() ? std::format("Gamepad 0x{:X}", id.code) : std::format("Gamepad {}", shared);
            }

            if(id.domain == Domain::Pointer && !shared.empty())
            {
                return std::format("Pointer {}", shared);
            }
            if(id.domain == Domain::Sensor)
            {
                return shared.empty() ? std::format("Sensor 0x{:X}", id.code) : std::string(shared);
            }
            if(id.domain == Domain::Generic)
            {
                if(std::string name = Input::Standard::Generic::name(id); !name.empty())
                {
                    return name;
                }
            }

            return std::format("Standard 0x{:X}:0x{:X}", static_cast<unsigned int>(id.domain), id.code);
        }

        [[nodiscard]] std::string_view controlKindName(Input::Types::ControlKind kind) noexcept
        {
            switch(kind)
            {
            case Input::Types::ControlKind::Unknown:
                return "Unknown kind";
            case Input::Types::ControlKind::Button:
                return "Button";
            case Input::Types::ControlKind::Axis:
                return "Axis";
            case Input::Types::ControlKind::Switch:
                return "Switch";
            case Input::Types::ControlKind::HatSwitch:
                return "Hat switch";
            }
            return "Unknown kind";
        }

        [[nodiscard]] std::string_view valueKindName(Input::Types::ValueKind kind) noexcept
        {
            using Kind = Input::Types::ValueKind;
            switch(kind)
            {
            case Kind::None:
                return "None";
            case Kind::Boolean:
                return "Boolean";
            case Kind::SignedInteger:
                return "Signed integer";
            case Kind::UnsignedInteger:
                return "Unsigned integer";
            case Kind::Float32:
                return "Float32";
            case Kind::Float64:
                return "Float64";
            case Kind::Vector2I64:
                return "Vector2I64";
            case Kind::Vector2U64:
                return "Vector2U64";
            case Kind::Vector2F32:
                return "Vector2F32";
            case Kind::Vector2F64:
                return "Vector2F64";
            case Kind::Vector3I64:
                return "Vector3I64";
            case Kind::Vector3U64:
                return "Vector3U64";
            case Kind::Vector3F32:
                return "Vector3F32";
            case Kind::Vector3F64:
                return "Vector3F64";
            case Kind::QuaternionF32:
                return "QuaternionF32";
            case Kind::QuaternionF64:
                return "QuaternionF64";
            case Kind::Spatial:
                return "Spatial";
            }
            return "Unknown value";
        }

        [[nodiscard]] std::string_view reportingName(Input::Types::ReportingMode reporting) noexcept
        {
            switch(reporting)
            {
            case Input::Types::ReportingMode::Absolute:
                return "Absolute";
            case Input::Types::ReportingMode::Relative:
                return "Relative";
            }
            return "Unknown reporting";
        }

        [[nodiscard]] std::string_view deviceOriginName(Input::Types::DeviceOrigin origin) noexcept
        {
            switch(origin)
            {
            case Input::Types::DeviceOrigin::Physical:
                return "Physical";
            case Input::Types::DeviceOrigin::Virtual:
                return "Virtual";
            case Input::Types::DeviceOrigin::OperatingSystemService:
                return "Operating-system service";
            }
            return "Unknown origin";
        }

        void appendListItem(std::string &list, std::string_view item)
        {
            if(!list.empty())
            {
                list.append(", ");
            }
            list.append(item);
        }

        void appendDeviceCategories(std::string &list, Input::Types::DeviceCategory categories)
        {
            using Category = Input::Types::DeviceCategory;
            constexpr std::array categoryNames{
                std::pair{Category::Keyboard, std::string_view{"Keyboard"}},
                std::pair{Category::Pointer, std::string_view{"Pointer"}},
                std::pair{Category::GameController, std::string_view{"Game controller"}},
                std::pair{Category::TouchSurface, std::string_view{"Touch surface"}},
                std::pair{Category::Sensor, std::string_view{"Sensor"}},
                std::pair{Category::Pen, std::string_view{"Pen"}},
                std::pair{Category::Mouse, std::string_view{"Mouse"}},
            };

            for(const auto &[category, name] : categoryNames)
            {
                if(Input::Types::hasCategory(categories, category))
                {
                    appendListItem(list, name);
                }
            }
        }

        void appendElementFilters(std::string &result, const Types::Binding::ElementSelector &element)
        {
            std::string filters;
            if(element.controlKind.has_value())
            {
                appendListItem(filters, controlKindName(*element.controlKind));
            }
            if(element.valueKind.has_value())
            {
                appendListItem(filters, valueKindName(*element.valueKind));
            }
            if(element.reporting.has_value())
            {
                appendListItem(filters, reportingName(*element.reporting));
            }
            if(element.singleControl)
            {
                appendListItem(filters, "unique control");
            }
            if(!filters.empty())
            {
                result.append(std::format(" ({})", filters));
            }
        }

        [[nodiscard]] std::string selectorName(const Types::Binding::ControlSelector &selector)
        {
            const Types::Binding::ElementSelector &element = selector.element;
            std::string result;

            if(element.standard.has_value())
            {
                result = standardControlName(*element.standard);
            }
            if(element.hid.has_value())
            {
                if(!result.empty())
                {
                    result.append(" / ");
                }
                result.append(std::format("HID 0x{:04X}:0x{:04X}", element.hid->usagePage, element.hid->usage));
                if(element.hid->collection != 0)
                {
                    result.append(std::format(" collection {}", element.hid->collection));
                }
                if(element.hid->reportId != 0)
                {
                    result.append(std::format(" report {}", element.hid->reportId));
                }
                if(element.hid->component != 0)
                {
                    result.append(std::format(" component {}", element.hid->component));
                }
            }
            if(element.persistentKey.has_value())
            {
                if(!result.empty())
                {
                    result.append(" / ");
                }
                result.append(*element.persistentKey);
            }
            if(result.empty())
            {
                result = "Any control";
            }

            appendElementFilters(result, element);

            std::string deviceFilters;
            if(selector.device.persistentKey.has_value())
            {
                appendListItem(deviceFilters, *selector.device.persistentKey);
            }
            if(selector.device.origin.has_value())
            {
                appendListItem(deviceFilters, deviceOriginName(*selector.device.origin));
            }
            if(selector.device.vendorId.has_value())
            {
                appendListItem(deviceFilters, std::format("VID {:04X}", *selector.device.vendorId));
            }
            if(selector.device.productId.has_value())
            {
                appendListItem(deviceFilters, std::format("PID {:04X}", *selector.device.productId));
            }
            appendDeviceCategories(deviceFilters, selector.device.categories);
            if(selector.device.singleDevice)
            {
                appendListItem(deviceFilters, "unique device");
            }
            if(!deviceFilters.empty())
            {
                result.append(std::format(" @ {}", deviceFilters));
            }

            return result;
        }
    } // namespace

    std::string controlsToString(std::span<const Types::Binding::ControlSelector> controls)
    {
        std::string result;
        for(const Types::Binding::ControlSelector &control : controls)
        {
            if(!result.empty())
            {
                result.append(" + ");
            }
            result.append(selectorName(control));
        }
        return result;
    }
} // namespace GameWIP::Action
