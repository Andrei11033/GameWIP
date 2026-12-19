/// @file control_changes.cpp
/// @brief Debug reports for Input and sensor changes.

#include "control_events.h"
#include "runtime/diagnostics/internal/input_control_helpers.h"

#include "event_format.h"
#include "logger/logging.h"
#include "logger/message_format.h"
#include "runtime/logging.h"

#include <string>
#include <string_view>
#include <variant>

namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents
{
    namespace Logger = GameWIP::Logger;
    namespace Types = GameWIP::Input::Types;
    namespace Format = GameWIP::Game::RuntimeDiagnostics::InputEventFormat;
    namespace Helpers = GameWIP::Game::RuntimeDiagnostics::InputControlEvents::Internal;
    using LogArea = GameWIP::Game::Logging::Area;

    namespace
    {
        /// ------------------------------------------------------------
        /// Debug control changes
        /// ------------------------------------------------------------

        void logAggregateControlChange(const GameWIP::Input::System &input, const Types::Event &event, const Types::ControlEvent &controlEvent)
        {
            const Types::DeviceInfo *device = Helpers::findDevice(input, controlEvent.device);
            const std::string name = Helpers::controlName(device, controlEvent.identity);
            const std::string_view category = Helpers::controlCategory(device, controlEvent.identity);
            if(event.kind == Types::EventKind::ControlInvalidated)
            {
                Logger::Record record = Logger::record()
                                            .field("event_sequence", event.sequence)
                                            .field("cause", Format::eventCause(event.cause))
                                            .field("control_validity", "unavailable")
                                            .field("previous_active", controlEvent.previousActive);
                Helpers::addDeviceFields(record, device, controlEvent.device);
                Helpers::addIdentityFields(record, controlEvent.identity);
                Logger::debug(LogArea::Input, record, "{} unavailable [device #{}]", Logger::code(name), Logger::number(controlEvent.device.slot));
                return;
            }

            const std::string_view action = controlEvent.active ? "pressed" : "released";

            Logger::Record record = Logger::record().field("event_sequence", event.sequence).field("cause", Format::eventCause(event.cause));
            Helpers::addIdentityFields(record, controlEvent.identity);

            Logger::debug(
                LogArea::Input,
                record,
                "{} {}: {} [device #{}]",
                Logger::code(category),
                action,
                Logger::code(name),
                Logger::number(controlEvent.device.slot));
        }

        void logAggregateValueChange(const GameWIP::Input::System &input, const Types::Event &event, const Types::ControlValueEvent &valueEvent)
        {
            const std::string currentValue = Format::value(valueEvent.value);
            const std::string previousValue = Format::value(valueEvent.previousValue);
            const Types::DeviceInfo *device = Helpers::findDevice(input, valueEvent.device);
            const std::string name = Helpers::controlName(device, valueEvent.identity);

            Logger::Record record = Logger::record()
                                        .field("event_sequence", event.sequence)
                                        .field("cause", Format::eventCause(event.cause))
                                        .field("value_kind", Format::valueKind(valueEvent.kind))
                                        .field("reporting_mode", Format::reportingMode(valueEvent.reporting))
                                        .field("value_validity", Format::valueValidity(valueEvent.validity))
                                        .field("value", currentValue);
            Helpers::addDeviceFields(record, device, valueEvent.device);
            Helpers::addIdentityFields(record, valueEvent.identity);
            if(valueEvent.previousKnown)
            {
                record.field("previous_value", previousValue);
            }

            if(event.kind == Types::EventKind::ControlInvalidated)
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "value: {} unavailable [device #{}]",
                    Logger::code(name),
                    Logger::number(valueEvent.device.slot));
                return;
            }

            if(valueEvent.reporting == Types::ReportingMode::Relative)
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "value: {} (delta={}) [device #{}]",
                    Logger::code(name),
                    Logger::number(currentValue),
                    Logger::number(valueEvent.device.slot));
            }
            else if(valueEvent.previousKnown)
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "value: {} ({} -> {}) [device #{}]",
                    Logger::code(name),
                    Logger::number(previousValue),
                    Logger::number(currentValue),
                    Logger::number(valueEvent.device.slot));
            }
            else
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "value: {} (current={}) [device #{}]",
                    Logger::code(name),
                    Logger::number(currentValue),
                    Logger::number(valueEvent.device.slot));
            }
        }

        void logInputControlChange(const Types::ElementEvent &elementEvent, const Types::ElementInfo *element)
        {
            const bool *current = std::get_if<bool>(&elementEvent.value);
            const bool *previous = elementEvent.previousKnown ? std::get_if<bool>(&elementEvent.previousValue) : nullptr;
            if(current == nullptr)
            {
                return;
            }

            const bool firstPress = previous == nullptr && *current;
            if(previous == nullptr && !firstPress)
            {
                return;
            }

            const std::string name = Helpers::controlName(element, elementEvent.id);
            const std::string_view category = Helpers::controlCategory(element);
            const std::string_view backend = element == nullptr ? std::string_view{"unknown"} : Format::backend(element->authoritativeBackend);
            const std::string_view provenance = element == nullptr ? std::string_view{"unknown"} : Format::valueProvenance(element->provenance);
            Logger::Record record = Logger::record().field("value_provenance", provenance);
            if(firstPress)
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "{} pressed: {} [device #{}, {}]",
                    Logger::code(category),
                    Logger::code(name),
                    Logger::number(elementEvent.id.device.slot),
                    Logger::code(backend));
            }
            else if(*current == *previous)
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "{} state: {} (unchanged) [device #{}, {}]",
                    Logger::code(category),
                    Logger::code(name),
                    Logger::number(elementEvent.id.device.slot),
                    Logger::code(backend));
            }
            else
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "{} {}: {} [device #{}, {}]",
                    Logger::code(category),
                    *current ? "pressed" : "released",
                    Logger::code(name),
                    Logger::number(elementEvent.id.device.slot),
                    Logger::code(backend));
            }
        }

        void logInputControlRaw(const Types::ElementEvent &elementEvent, const Types::ElementInfo *element, bool sensorControl)
        {
            if(element == nullptr || Helpers::isSensorControl(element) != sensorControl)
            {
                return;
            }

            const bool relative = element->reporting == Types::ReportingMode::Relative;
            const std::string_view backend = Format::backend(element->authoritativeBackend);
            const std::string currentValue = Format::value(elementEvent.value);
            Logger::Record record = Logger::record()
                                        .field("value_kind", Format::valueKind(element->kind))
                                        .field("reporting_mode", Format::reportingMode(element->reporting))
                                        .field("value_provenance", Format::valueProvenance(element->provenance));
            if(relative)
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "value: {} (delta={}) [device #{}, {}]",
                    Logger::code(Helpers::controlName(element, elementEvent.id)),
                    Logger::number(currentValue),
                    Logger::number(elementEvent.id.device.slot),
                    Logger::code(backend));
                return;
            }

            if(!elementEvent.previousKnown)
            {
                Logger::debug(
                    LogArea::Input,
                    record,
                    "value: {} (current={}) [device #{}, {}]",
                    Logger::code(Helpers::controlName(element, elementEvent.id)),
                    Logger::number(currentValue),
                    Logger::number(elementEvent.id.device.slot),
                    Logger::code(backend));
                return;
            }

            const std::string previousValue = Format::value(elementEvent.previousValue);
            Logger::debug(
                LogArea::Input,
                record,
                "value: {} ({} -> {}) [device #{}, {}]",
                Logger::code(Helpers::controlName(element, elementEvent.id)),
                Logger::number(previousValue),
                Logger::number(currentValue),
                Logger::number(elementEvent.id.device.slot),
                Logger::code(backend));
        }

    } // namespace

    /// ------------------------------------------------------------
    /// Runtime logging entry points
    /// ------------------------------------------------------------

    void logChange(
        const GameWIP::Input::System &input,
        const GameWIP::Input::Types::Event &event,
        bool includeControlEvents,
        bool includeSensorEvents)
    {
        const Types::ControlValueEvent *valueEvent = std::get_if<Types::ControlValueEvent>(&event.data);
        if(valueEvent != nullptr)
        {
            const bool sensorControl = Helpers::isSensorControl(valueEvent->identity);
            if((sensorControl && includeSensorEvents) || (!sensorControl && includeControlEvents))
            {
                logAggregateValueChange(input, event, *valueEvent);
            }
            return;
        }

        const Types::ControlEvent *controlEvent = std::get_if<Types::ControlEvent>(&event.data);
        if(controlEvent != nullptr)
        {
            const bool sensorControl = Helpers::isSensorControl(controlEvent->identity);
            if((sensorControl && includeSensorEvents) || (!sensorControl && includeControlEvents))
            {
                logAggregateControlChange(input, event, *controlEvent);
            }
            return;
        }

        const Types::ElementEvent *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
        if(elementEvent == nullptr)
        {
            return;
        }

        const Types::DeviceInfo *device = Helpers::findDevice(input, elementEvent->id.device);
        const Types::ElementInfo *element = Helpers::findElement(device, elementEvent->id);
        const bool sensorControl = Helpers::isSensorControl(element);
        if((sensorControl && !includeSensorEvents) || (!sensorControl && !includeControlEvents))
        {
            return;
        }

        if(!sensorControl && std::holds_alternative<bool>(elementEvent->value))
        {
            logInputControlChange(*elementEvent, element);
            return;
        }

        logInputControlRaw(*elementEvent, element, sensorControl);
    }

} // namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents
