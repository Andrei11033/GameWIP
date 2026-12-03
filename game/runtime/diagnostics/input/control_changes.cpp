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

        void logInputControlChange(const Types::ElementEvent &elementEvent, const Types::ElementInfo *element)
        {
            const bool *current = std::get_if<bool>(&elementEvent.value);
            const bool *previous = elementEvent.previousKnown ? std::get_if<bool>(&elementEvent.previousValue) : nullptr;
            if(current == nullptr)
            {
                return;
            }

            const bool firstPress = previous == nullptr && *current && Helpers::isEventDrivenDiscreteControl(element);
            if(previous == nullptr && !firstPress)
            {
                return;
            }

            const std::string name = Helpers::controlName(element, elementEvent.id);
            const std::string_view category = Helpers::controlCategory(element);
            const std::string_view backend = element == nullptr ? std::string_view{"unknown"} : Format::backend(element->authoritativeBackend);
            if(firstPress)
            {
                Logger::debug(
                    LogArea::Input,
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
                    "{} {}: {} ({} -> {}) [device #{}, {}]",
                    Logger::code(category),
                    *current ? "pressed" : "released",
                    Logger::code(name),
                    Logger::number(*previous),
                    Logger::number(*current),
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
            const std::string_view category = Helpers::controlCategory(element);
            const std::string_view backend = Format::backend(element->authoritativeBackend);
            if(!relative && !elementEvent.previousKnown && !Helpers::isPointerPosition(element))
            {
                return;
            }

            const std::string currentValue = Format::value(elementEvent.value);
            if(relative)
            {
                Logger::debug(
                    LogArea::Input,
                    "{} value: {} (delta={}) [device #{}, {}, {}]",
                    Logger::code(category),
                    Logger::code(Helpers::controlName(element, elementEvent.id)),
                    Logger::number(currentValue),
                    Logger::number(elementEvent.id.device.slot),
                    Logger::code(backend),
                    Logger::code(Format::valueProvenance(element->provenance)));
                return;
            }

            if(!elementEvent.previousKnown)
            {
                Logger::debug(
                    LogArea::Input,
                    "{} value: {} (current={}) [device #{}, {}, {}]",
                    Logger::code(category),
                    Logger::code(Helpers::controlName(element, elementEvent.id)),
                    Logger::number(currentValue),
                    Logger::number(elementEvent.id.device.slot),
                    Logger::code(backend),
                    Logger::code(Format::valueProvenance(element->provenance)));
                return;
            }

            const std::string previousValue = Format::value(elementEvent.previousValue);
            Logger::debug(
                LogArea::Input,
                "{} value: {} ({} -> {}) [device #{}, {}, {}]",
                Logger::code(category),
                Logger::code(Helpers::controlName(element, elementEvent.id)),
                Logger::number(previousValue),
                Logger::number(currentValue),
                Logger::number(elementEvent.id.device.slot),
                Logger::code(backend),
                Logger::code(Format::valueProvenance(element->provenance)));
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
