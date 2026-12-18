/// @file control_trace.cpp
/// @brief Trace reports for detailed Input control and text events.

#include "control_events.h"
#include "runtime/diagnostics/internal/input_control_helpers.h"

#include "event_format.h"
#include "logger/logging.h"
#include "logger/message_format.h"
#include "runtime/logging.h"

#include <string>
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
        /// Trace event details
        /// ------------------------------------------------------------

        void logInputEventTrace(
            const GameWIP::Input::System &input,
            const Types::Event &event,
            std::uint64_t captureSequence,
            bool includeControlEvents,
            bool includeSensorEvents)
        {
            const bool elementEventKind = event.kind == Types::EventKind::ElementChanged || event.kind == Types::EventKind::ElementRepeated ||
                                          event.kind == Types::EventKind::ElementInvalidated;
            const Types::ControlEvent *selectedControlEvent =
                event.kind == Types::EventKind::ControlChanged || event.kind == Types::EventKind::ControlInvalidated
                    ? std::get_if<Types::ControlEvent>(&event.data)
                    : nullptr;
            const Types::ControlValueEvent *selectedValueEvent =
                event.kind == Types::EventKind::ControlValueChanged || event.kind == Types::EventKind::ControlInvalidated
                    ? std::get_if<Types::ControlValueEvent>(&event.data)
                    : nullptr;
            const Types::ElementEvent *selectedElementEvent = elementEventKind ? std::get_if<Types::ElementEvent>(&event.data) : nullptr;
            if(elementEventKind && selectedElementEvent == nullptr)
            {
                return;
            }

            const Types::DeviceInfo *selectedDevice = nullptr;
            const Types::ElementInfo *selectedElement = nullptr;
            if(selectedElementEvent != nullptr)
            {
                selectedDevice = Helpers::findDevice(input, selectedElementEvent->id.device);
                selectedElement = Helpers::findElement(selectedDevice, selectedElementEvent->id);
                const bool sensorControl = Helpers::isSensorControl(selectedElement);
                if((sensorControl && !includeSensorEvents) || (!sensorControl && !includeControlEvents))
                {
                    return;
                }
            }
            else if(selectedControlEvent != nullptr)
            {
                const bool sensorControl = Helpers::isSensorControl(selectedControlEvent->identity);
                if((sensorControl && !includeSensorEvents) || (!sensorControl && !includeControlEvents))
                {
                    return;
                }
            }
            else if(selectedValueEvent != nullptr)
            {
                const bool sensorControl = Helpers::isSensorControl(selectedValueEvent->identity);
                if((sensorControl && !includeSensorEvents) || (!sensorControl && !includeControlEvents))
                {
                    return;
                }
            }
            else if(!includeControlEvents)
            {
                return;
            }

            // Build structured fields for the complete event.
            Logger::Record record = Helpers::eventRecord(event, captureSequence);
            switch(event.kind)
            {
            case Types::EventKind::ControlChanged:
            {
                const Types::ControlEvent *controlEvent = selectedControlEvent;
                if(controlEvent == nullptr)
                {
                    break;
                }

                const Types::DeviceInfo *device = Helpers::findDevice(input, controlEvent->device);
                const std::string name = Helpers::controlName(device, controlEvent->identity);
                const std::string_view category = Helpers::controlCategory(device, controlEvent->identity);
                Helpers::addDeviceFields(record, device, controlEvent->device);
                Helpers::addIdentityFields(record, controlEvent->identity);
                record.field("previous_active", controlEvent->previousActive).field("active", controlEvent->active);

                Logger::trace(
                    LogArea::Input,
                    record,
                    "{} \"{}\": {} -> {} [device #{}]",
                    Logger::code(category),
                    Logger::quoted(name),
                    controlEvent->previousActive,
                    controlEvent->active,
                    Logger::number(controlEvent->device.slot));
                break;
            }
            case Types::EventKind::ControlValueChanged:
            case Types::EventKind::ControlInvalidated:
            {
                if(selectedControlEvent != nullptr)
                {
                    const Types::DeviceInfo *device = Helpers::findDevice(input, selectedControlEvent->device);
                    const std::string name = Helpers::controlName(device, selectedControlEvent->identity);
                    const std::string_view category = Helpers::controlCategory(device, selectedControlEvent->identity);
                    Helpers::addDeviceFields(record, device, selectedControlEvent->device);
                    Helpers::addIdentityFields(record, selectedControlEvent->identity);
                    record.field("control_validity", "unavailable").field("previous_active", selectedControlEvent->previousActive);

                    Logger::trace(
                        LogArea::Input,
                        record,
                        "{} \"{}\": unavailable [device #{}]",
                        Logger::code(category),
                        Logger::quoted(name),
                        Logger::number(selectedControlEvent->device.slot));
                    break;
                }

                const Types::ControlValueEvent *valueEvent = selectedValueEvent;
                if(valueEvent == nullptr)
                {
                    break;
                }

                const Types::DeviceInfo *device = Helpers::findDevice(input, valueEvent->device);
                const std::string name = Helpers::controlName(device, valueEvent->identity);
                const std::string value = Format::value(valueEvent->value);
                Helpers::addDeviceFields(record, device, valueEvent->device);
                Helpers::addIdentityFields(record, valueEvent->identity);
                record.field("control", name)
                    .field("value_kind", Format::valueKind(valueEvent->kind))
                    .field("reporting_mode", Format::reportingMode(valueEvent->reporting))
                    .field("value", value)
                    .field("value_validity", Format::valueValidity(valueEvent->validity));
                if(valueEvent->previousKnown)
                {
                    record.field("previous_value", Format::value(valueEvent->previousValue));
                }

                if(event.kind == Types::EventKind::ControlInvalidated)
                {
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Input value unavailable: {} [device #{}]",
                        Logger::quoted(name),
                        Logger::number(valueEvent->device.slot));
                }
                else if(valueEvent->reporting == Types::ReportingMode::Relative)
                {
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Input value: {} (delta={}) [device #{}]",
                        Logger::quoted(name),
                        Logger::number(value),
                        Logger::number(valueEvent->device.slot));
                }
                else if(valueEvent->previousKnown)
                {
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Input value: {} ({} -> {}) [device #{}]",
                        Logger::quoted(name),
                        Logger::number(Format::value(valueEvent->previousValue)),
                        Logger::number(value),
                        Logger::number(valueEvent->device.slot));
                }
                else
                {
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Input value: {} (current={}) [device #{}]",
                        Logger::quoted(name),
                        Logger::number(value),
                        Logger::number(valueEvent->device.slot));
                }
                break;
            }
            case Types::EventKind::ElementChanged:
            case Types::EventKind::ElementRepeated:
            case Types::EventKind::ElementInvalidated:
            {
                const Types::ElementEvent *elementEvent = selectedElementEvent;
                if(elementEvent == nullptr)
                {
                    break;
                }
                const Types::DeviceInfo *device = selectedDevice;
                const Types::ElementInfo *element = selectedElement;
                // Add device, element, and source identity before formatting the value.
                const std::string name = Helpers::controlName(element, elementEvent->id);
                Helpers::addDeviceFields(record, device, elementEvent->id.device);
                record.field("element_slot", elementEvent->id.slot)
                    .field("element_generation", elementEvent->id.generation)
                    .field("control", name)
                    .field("value_kind", Format::valueKind(static_cast<Types::ValueKind>(elementEvent->value.index())));
                if(element != nullptr)
                {
                    record.field("reporting_mode", Format::reportingMode(element->reporting))
                        .field("authoritative_backend", Format::backend(element->authoritativeBackend))
                        .field("component_count", element->components.size())
                        .field("value_provenance", Format::valueProvenance(element->provenance));
                    if(!element->persistentKey.empty())
                    {
                        record.field("persistent_key", element->persistentKey);
                    }

                    if(element->identity.standard.has_value())
                    {
                        record.field("standard_domain", Format::standardDomain(element->identity.standard->domain))
                            .field("standard_code", element->identity.standard->code);
                    }

                    if(element->identity.hid.has_value())
                    {
                        record.field("hid_usage_page", element->identity.hid->usagePage)
                            .field("hid_usage", element->identity.hid->usage)
                            .field("hid_collection", element->identity.hid->collection)
                            .field("hid_report_id", element->identity.hid->reportId)
                            .field("hid_component", element->identity.hid->component);
                    }
                }

                // Render the change according to its reporting mode and known history.
                const bool relative = element != nullptr && element->reporting == Types::ReportingMode::Relative;
                const std::string currentValue = Format::value(elementEvent->value);
                if(event.kind == Types::EventKind::ElementInvalidated)
                {
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Control unavailable: {} \"{}\" [device #{}]",
                        Logger::code(Helpers::controlCategory(element)),
                        Logger::quoted(name),
                        Logger::number(elementEvent->id.device.slot));
                    break;
                }

                if(const bool *current = std::get_if<bool>(&elementEvent->value); current != nullptr)
                {
                    const bool *previous = elementEvent->previousKnown ? std::get_if<bool>(&elementEvent->previousValue) : nullptr;
                    if(previous != nullptr)
                    {
                        Logger::trace(
                            LogArea::Input,
                            record,
                            "Input {} \"{}\": {} -> {} [device #{}]",
                            Logger::code(Helpers::controlCategory(element)),
                            Logger::quoted(name),
                            *previous,
                            *current,
                            Logger::number(elementEvent->id.device.slot));
                    }
                    else
                    {
                        Logger::trace(
                            LogArea::Input,
                            record,
                            "Input {} \"{}\": current={} [device #{}]",
                            Logger::code(Helpers::controlCategory(element)),
                            Logger::quoted(name),
                            *current,
                            Logger::number(elementEvent->id.device.slot));
                    }
                }
                else if(relative)
                {
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Input {} \"{}\": delta={} [device #{}]",
                        Logger::code("value"),
                        Logger::quoted(name),
                        Logger::number(currentValue),
                        Logger::number(elementEvent->id.device.slot));
                }
                else if(elementEvent->previousKnown)
                {
                    const std::string previousValue = Format::value(elementEvent->previousValue);
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Input {} \"{}\": {} -> {} [device #{}]",
                        Logger::code(Helpers::controlCategory(element)),
                        Logger::quoted(name),
                        Logger::number(previousValue),
                        Logger::number(currentValue),
                        Logger::number(elementEvent->id.device.slot));
                }
                else
                {
                    Logger::trace(
                        LogArea::Input,
                        record,
                        "Input {} \"{}\": current={} [device #{}]",
                        Logger::code(Helpers::controlCategory(element)),
                        Logger::quoted(name),
                        Logger::number(currentValue),
                        Logger::number(elementEvent->id.device.slot));
                }
                break;
            }

            case Types::EventKind::DeviceConnected:
            case Types::EventKind::DeviceDisconnected:
            case Types::EventKind::DeviceChanged:
                // Device lifecycle reports are handled by events.cpp.
                break;

            case Types::EventKind::TextCommitted:
            case Types::EventKind::CompositionStarted:
            case Types::EventKind::CompositionUpdated:
            case Types::EventKind::CompositionFinished:
            {
                const Types::TextEvent *textEvent = std::get_if<Types::TextEvent>(&event.data);
                if(textEvent == nullptr)
                {
                    break;
                }
                // Keep text content private while retaining composition metadata.
                record.field("surface", textEvent->surface.value)
                    .field("text_bytes", textEvent->utf8.size())
                    .field("selection_start_bytes", textEvent->selectionStartBytes)
                    .field("selection_length_bytes", textEvent->selectionLengthBytes)
                    .field("canceled", textEvent->canceled);
                Logger::trace(
                    LogArea::Input,
                    record,
                    "Input text on surface #{} ({} bytes)",
                    Logger::number(textEvent->surface.value),
                    Logger::number(textEvent->utf8.size()));
                break;
            }
            }
        }
    } // namespace

    void logTrace(
        const GameWIP::Input::System &input,
        const GameWIP::Input::Types::Event &event,
        std::uint64_t captureSequence,
        bool includeControlEvents,
        bool includeSensorEvents)
    {
        logInputEventTrace(input, event, captureSequence, includeControlEvents, includeSensorEvents);
    }
} // namespace GameWIP::Game::RuntimeDiagnostics::InputControlEvents
