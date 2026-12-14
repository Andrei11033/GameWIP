/// @file input_control_helpers.cpp
/// @brief Shared device and event metadata for runtime Input reports.

#include "../input_control_helpers.h"

#include "runtime/diagnostics/input/event_format.h"
#include "input/standard.h"

#include <algorithm>
#include <format>
#include <string>
#include <string_view>

namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents::Internal
{
    namespace Standard = GameWIP::Input::Standard;
    namespace Format = GameWIP::Game::RuntimeDiagnostics::InputEventFormat;

    namespace
    {
        [[nodiscard]] std::string_view inputControlCategoryName(Types::ControlCategory category) noexcept
        {
            switch(category)
            {
            case Types::ControlCategory::Key:
                return "key";
            case Types::ControlCategory::Button:
                return "button";
            case Types::ControlCategory::Axis:
                return "axis";
            case Types::ControlCategory::Slider:
                return "slider";
            case Types::ControlCategory::Hat:
                return "hat";
            case Types::ControlCategory::Dial:
                return "dial";
            case Types::ControlCategory::Wheel:
                return "wheel";
            case Types::ControlCategory::Touch:
                return "touch";
            case Types::ControlCategory::Sensor:
                return "sensor";
            case Types::ControlCategory::Pointer:
                return "pointer";
            case Types::ControlCategory::Switch:
                return "switch";
            case Types::ControlCategory::None:
                return "control";
            }
            return "control";
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Control lookup and classification
    /// ------------------------------------------------------------

    [[nodiscard]] const Types::DeviceInfo *findDevice(const GameWIP::Input::System &input, Types::DeviceId id)
    {
        const auto deviceResult = input.findDevice(id);
        if(!deviceResult.ok())
        {
            return nullptr;
        }
        return deviceResult.value();
    }

    [[nodiscard]] const Types::ElementInfo *findElement(const Types::DeviceInfo *device, Types::ElementId id)
    {
        if(device == nullptr)
        {
            return nullptr;
        }

        const auto found = std::find_if(
            device->elements.begin(),
            device->elements.end(),
            [id](const Types::ElementInfo &candidate)
            {
                return candidate.id == id;
            });
        return found == device->elements.end() ? nullptr : &*found;
    }

    [[nodiscard]] std::string controlName(const Types::ElementInfo *element, Types::ElementId id)
    {
        if(element != nullptr && element->provenance == Types::ValueProvenance::DecoderAuthored && !element->name.empty())
        {
            return element->name;
        }

        if(element != nullptr && element->identity.standard.has_value())
        {
            if(std::string name = Format::controlName(*element->identity.standard); !name.empty())
            {
                return name;
            }
        }

        if(element != nullptr && element->identity.hid.has_value())
        {
            return Format::controlName(*element->identity.hid);
        }

        if(element != nullptr && !element->name.empty())
        {
            return element->name;
        }
        return std::format("Element {}", id.slot);
    }

    [[nodiscard]] std::string controlName(const Types::DeviceInfo *device, Types::ControlIdentity identity)
    {
        if(device != nullptr)
        {
            const auto found = std::find_if(
                device->elements.begin(),
                device->elements.end(),
                [identity](const Types::ElementInfo &candidate)
                {
                    return candidate.provenance == Types::ValueProvenance::DecoderAuthored && candidate.identity == identity &&
                           !candidate.name.empty();
                });
            if(found != device->elements.end())
            {
                return found->name;
            }
        }
        return Format::controlName(identity);
    }

    [[nodiscard]] std::string_view controlCategory(Types::ControlIdentity identity) noexcept
    {
        if(identity.standard.has_value())
        {
            switch(identity.standard->domain)
            {
            case Types::StandardDomain::Keyboard:
                return "key";
            case Types::StandardDomain::Mouse:
                if(*identity.standard == Standard::Mouse::Movement || *identity.standard == Standard::Mouse::Wheel)
                {
                    return "value";
                }
                return "button";
            case Types::StandardDomain::Gamepad:
                return "button";
            case Types::StandardDomain::Pointer:
                return "value";
            case Types::StandardDomain::Sensor:
                return "value";
            case Types::StandardDomain::Generic:
                return inputControlCategoryName(Standard::Generic::category(*identity.standard));
            case Types::StandardDomain::None:
                break;
            }
        }

        if(identity.hid.has_value())
        {
            if(identity.hid->usagePage == 0x07)
            {
                return "key";
            }
            if(identity.hid->usagePage == 0x09)
            {
                return "button";
            }
            if(identity.hid->usagePage == 0x20)
            {
                return "value";
            }
        }
        return "control";
    }

    [[nodiscard]] std::string_view controlCategory(const Types::ElementInfo *element)
    {
        if(element != nullptr && element->identity.standard.has_value())
        {
            const Types::StandardId id = *element->identity.standard;
            switch(id.domain)
            {
            case Types::StandardDomain::Keyboard:
                return "key";
            case Types::StandardDomain::Mouse:
                if(id == Standard::Mouse::Movement)
                {
                    return "value";
                }

                if(id == Standard::Mouse::Wheel)
                {
                    return "value";
                }
                return "button";
            case Types::StandardDomain::Gamepad:
                if(id == Standard::Gamepad::LeftStick || id == Standard::Gamepad::RightStick || id == Standard::Gamepad::LeftTrigger ||
                   id == Standard::Gamepad::RightTrigger)
                {
                    return "axis";
                }
                return element->kind == Types::ValueKind::Boolean ? "button" : "value";
            case Types::StandardDomain::Pointer:
                return "value";
            case Types::StandardDomain::Sensor:
                return "value";
            case Types::StandardDomain::Generic:
                return inputControlCategoryName(Standard::Generic::category(id));
            case Types::StandardDomain::None:
                break;
            }
        }

        if(element != nullptr && element->identity.hid.has_value() && element->identity.hid->usagePage == 0x07)
        {
            return "key";
        }

        if(element != nullptr && element->identity.hid.has_value() && element->identity.hid->usagePage == 0x09)
        {
            return "button";
        }

        if(element != nullptr && element->identity.hid.has_value() && element->identity.hid->usagePage == 0x20)
        {
            return "value";
        }

        if(element != nullptr && element->identity.hid.has_value() && element->identity.hid->usagePage == 0x01)
        {
            const std::uint32_t usage = element->identity.hid->usage;
            if(usage >= 0x30 && usage <= 0x37)
            {
                return "axis";
            }

            if(usage == 0x38)
            {
                return "value";
            }

            if(usage == 0x39)
            {
                return "hat switch";
            }
        }
        return element != nullptr && element->kind == Types::ValueKind::Boolean ? "button" : "value";
    }

    [[nodiscard]] std::string_view controlCategory(const Types::DeviceInfo *device, Types::ControlIdentity identity)
    {
        if(device != nullptr)
        {
            const auto found = std::find_if(
                device->elements.begin(),
                device->elements.end(),
                [identity](const Types::ElementInfo &candidate)
                {
                    return candidate.provenance == Types::ValueProvenance::DecoderAuthored && candidate.identity == identity;
                });
            if(found != device->elements.end())
            {
                return controlCategory(&*found);
            }
        }
        return controlCategory(identity);
    }

    [[nodiscard]] bool isSensorControl(const Types::ElementInfo *element) noexcept
    {
        return element != nullptr && isSensorControl(element->identity);
    }

    [[nodiscard]] bool isSensorControl(Types::ControlIdentity identity) noexcept
    {
        if(identity.standard.has_value())
        {
            if(identity.standard->domain == Types::StandardDomain::Sensor)
            {
                return true;
            }
            if(identity.standard->domain == Types::StandardDomain::Generic &&
               Standard::Generic::category(*identity.standard) == Types::ControlCategory::Sensor)
            {
                return true;
            }
        }
        return identity.hid.has_value() && identity.hid->usagePage == 0x20;
    }

    /// ------------------------------------------------------------
    /// Structured event metadata
    /// ------------------------------------------------------------

    [[nodiscard]] Logger::Record eventRecord(const Types::Event &event, std::uint64_t captureSequence)
    {
        Logger::Record record = Logger::record();
        record.field("capture_sequence", captureSequence)
            .field("event_sequence", event.sequence)
            .field("event_kind", Format::eventKind(event.kind))
            .field("cause", Format::eventCause(event.cause));
        if(event.timestamp.nativeTicks != 0)
        {
            record.field("native_ticks", event.timestamp.nativeTicks);
        }

        if(event.timestamp.nativeFrequency != 0)
        {
            record.field("native_frequency", event.timestamp.nativeFrequency).field("native_clock_domain", event.timestamp.nativeClockDomain);
        }
        return record;
    }

    void addDeviceFields(Logger::Record &record, const Types::DeviceInfo *device, Types::DeviceId id)
    {
        record.field("device_system_instance", id.instance).field("device_slot", id.slot).field("device_generation", id.generation);
        if(device == nullptr)
        {
            record.field("device_descriptor", "unavailable");
            return;
        }

        record.field("device_connected", device->connected);
    }

    void addIdentityFields(Logger::Record &record, Types::ControlIdentity identity)
    {
        if(identity.standard.has_value())
        {
            record.field("standard_domain", Format::standardDomain(identity.standard->domain)).field("standard_code", identity.standard->code);
        }
        if(identity.hid.has_value())
        {
            record.field("hid_usage_page", identity.hid->usagePage)
                .field("hid_usage", identity.hid->usage)
                .field("hid_collection", identity.hid->collection)
                .field("hid_report_id", identity.hid->reportId)
                .field("hid_component", identity.hid->component);
        }
    }
} // namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents::Internal
