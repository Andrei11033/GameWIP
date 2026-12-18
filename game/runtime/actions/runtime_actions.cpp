/// @file runtime_actions.cpp
/// @brief Defines and evaluates the runtime's application actions.

#include "runtime/actions/runtime_actions.h"

#include "runtime/actions/settings/action_map.h"
#include "runtime/logging.h"

#include "logger/logging.h"

#include <cstdint>
#include <string_view>
#include <utility>

namespace GameWIP::Game::Runtime
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Status = GameWIP::Status;
    namespace Logger = GameWIP::Logger;
    using LogArea = GameWIP::Game::Logging::Area;

    namespace
    {
        [[nodiscard]] std::string_view triggerName(Action::Types::Binding::TriggerKind trigger) noexcept
        {
            using Trigger = Action::Types::Binding::TriggerKind;
            switch(trigger)
            {
            case Trigger::Press:
                return "press";
            case Trigger::Release:
                return "release";
            case Trigger::Hold:
                return "hold";
            case Trigger::Tap:
                return "tap";
            case Trigger::Repeat:
                return "repeat";
            case Trigger::ValueChanged:
                return "value_changed";
            case Trigger::Text:
                return "text";
            }
            return "unknown";
        }

        void logActionTrigger(std::string_view actionKey, const Action::Types::Binding::TriggerEvent &event)
        {
            Logger::debug(LogArea::Runtime, "Action triggered: {}", actionKey);

            if(!Logger::shouldLog(Logger::Types::Level::Trace, LogArea::Runtime))
            {
                return;
            }

            auto record = Logger::record();
            record.field("action", actionKey)
                .field("action_id", event.action.value)
                .field("binding_id", event.binding.value)
                .field("trigger", triggerName(event.trigger))
                .field("active", event.active)
                .field("input_sequence", event.inputSequence)
                .field("control_available", event.control.isValid());

            if(event.control.device.isValid())
            {
                record.field("device_instance", event.control.device.instance)
                    .field("device_slot", event.control.device.slot)
                    .field("device_generation", event.control.device.generation);
            }

            if(event.control.element.isValid())
            {
                record.field("element_slot", event.control.element.slot).field("element_generation", event.control.element.generation);
            }

            if(event.control.identity.standard.has_value())
            {
                record.field("standard_domain", static_cast<std::uint32_t>(event.control.identity.standard->domain))
                    .field("standard_code", event.control.identity.standard->code);
            }

            if(event.control.identity.hid.has_value())
            {
                record.field("hid_usage_page", event.control.identity.hid->usagePage)
                    .field("hid_usage", event.control.identity.hid->usage)
                    .field("hid_collection", event.control.identity.hid->collection)
                    .field("hid_report", event.control.identity.hid->reportId)
                    .field("hid_component", event.control.identity.hid->component);
            }

            Logger::trace(LogArea::Runtime, record, "Action trigger");
        }
    } // namespace

    // ------------------------------------------------------------
    // Runtime Action callbacks
    // ------------------------------------------------------------

    void RuntimeActions::onExitTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr)
        {
            logActionTrigger("app.exit", event);
            actions->exitRequested_ = true;
        }
    }

    void RuntimeActions::onBindingReportTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr)
        {
            logActionTrigger("app.logBindings", event);
            actions->bindingReportRequested_ = true;
        }
    }

    // ------------------------------------------------------------
    // Map and processor lifecycle
    // ------------------------------------------------------------

    Status::Types::Result<void> RuntimeActions::initialize()
    {
        exitRequested_ = false;
        bindingReportRequested_ = false;

        const Settings::ActionMapCallbacks callbacks{
            .exit =
                {
                    .userData = this,
                    .onTriggered = &RuntimeActions::onExitTriggered,
                },
            .report =
                {
                    .userData = this,
                    .onTriggered = &RuntimeActions::onBindingReportTriggered,
                },
        };

        // Build and validate the fixed application map.
        auto map = Action::Map::create(Settings::actionMap(callbacks));
        if(!map.ok())
        {
            return Status::Types::Result<void>::failure(map.status());
        }

        // Seed the runtime processor from its programmer-defined bindings.
        auto profile = map.value().makeDefaultProfile();
        if(!profile.ok())
        {
            return Status::Types::Result<void>::failure(profile.status());
        }

        // Install the processor only after construction succeeds.
        auto processor = Action::Processor::create(map.value(), std::move(profile).value());
        if(!processor.ok())
        {
            return Status::Types::Result<void>::failure(processor.status());
        }

        processor_ = std::move(processor).value();
        return Status::Types::Result<void>::success();
    }

    Status::Types::Result<void> RuntimeActions::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Action::Types::Seconds elapsed)
    {
        return processor_.update(frame, devices, elapsed);
    }

    bool RuntimeActions::takeBindingReportRequest() noexcept
    {
        const bool requested = bindingReportRequested_;
        bindingReportRequested_ = false;
        return requested;
    }

    std::span<const Action::Types::Binding::Info> RuntimeActions::bindings() const noexcept
    {
        return processor_.profile().bindings();
    }

} // namespace GameWIP::Game::Runtime
