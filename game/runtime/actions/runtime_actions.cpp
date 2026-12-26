/// @file runtime_actions.cpp
/// @brief Defines and evaluates the runtime's application actions.

#include "runtime/actions/runtime_actions.h"

#include "runtime/actions/settings/action_map.h"
#include "runtime/logging.h"

#include "logger/logging.h"

#include <array>
#include <cstdint>
#include <format>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace GameWIP::Game::Runtime
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Status = GameWIP::Status;
    namespace Logger = GameWIP::Logger;
    using LogArea = GameWIP::Game::Logging::Area;

    namespace
    {
        [[nodiscard]] std::string componentLabel(std::uint8_t component)
        {
            switch(component)
            {
            case 0:
                return "X";
            case 1:
                return "Y";
            case 2:
                return "Z";
            default:
                return std::format("{}", static_cast<unsigned int>(component));
            }
        }

        [[nodiscard]] std::string bindingControlLabel(const Action::Types::Binding::Source &source)
        {
            if(const auto *chord = std::get_if<Action::Types::Binding::Chord>(&source))
            {
                return Action::controlsToString(chord->controls);
            }
            if(const auto *threshold = std::get_if<Action::Types::Binding::Threshold>(&source))
            {
                return Action::controlsToString(std::span{&threshold->control, 1});
            }
            if(const auto *value = std::get_if<Action::Types::Binding::Value>(&source))
            {
                return std::format(
                    "{} ({} component)",
                    Action::controlsToString(std::span{&value->control, 1}),
                    componentLabel(value->sourceComponent));
            }
            return "text input";
        }

        [[nodiscard]] std::string capturedControlLabel(const Action::Types::Binding::Captured &captured)
        {
            if(const auto *chord = std::get_if<Action::Types::Binding::CapturedChord>(&captured.source))
            {
                return std::format("{} (global chord)", Action::controlsToString(chord->controls));
            }
            const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured.source);
            return value == nullptr
                       ? std::string{"unknown control"}
                       : std::format("{} ({} component)", Action::controlsToString(std::span{&value->control, 1}), componentLabel(value->component));
        }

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

    void RuntimeActions::onBooleanRebindTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr)
        {
            logActionTrigger("app.rebindBoolean", event);
            actions->booleanRebindRequested_ = true;
        }
    }

    void RuntimeActions::onScalarDisplayTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr)
        {
            logActionTrigger("app.showScalar", event);
            actions->scalarDisplayRequested_ = true;
        }
    }

    void RuntimeActions::onScalarRebindTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr)
        {
            logActionTrigger("app.rebindScalar", event);
            actions->scalarRebindRequested_ = true;
        }
    }

    void RuntimeActions::onBooleanTestTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr)
        {
            actions->lastBooleanTrigger_ = event.trigger;
            if(actions->booleanTriggerCount_ != std::numeric_limits<std::uint64_t>::max())
            {
                ++actions->booleanTriggerCount_;
            }
        }
        logActionTrigger("test.boolean", event);
    }

    // ------------------------------------------------------------
    // Map and processor lifecycle
    // ------------------------------------------------------------

    Status::Types::Result<void> RuntimeActions::initialize()
    {
        exitRequested_ = false;
        bindingReportRequested_ = false;
        booleanRebindRequested_ = false;
        scalarRebindRequested_ = false;
        scalarDisplayRequested_ = false;
        bindingCapture_.reset();
        scalarTestAction_ = {};
        booleanTestAction_ = {};
        lastBooleanTrigger_.reset();
        booleanTriggerCount_ = 0;
        bindingCaptureIsScalar_ = false;
        booleanBindingLabel_ = "unbound";
        scalarBindingLabel_ = "unbound";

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
            .rebindBoolean =
                {
                    .userData = this,
                    .onTriggered = &RuntimeActions::onBooleanRebindTriggered,
                },
            .rebindScalar =
                {
                    .userData = this,
                    .onTriggered = &RuntimeActions::onScalarRebindTriggered,
                },
            .showScalar =
                {
                    .userData = this,
                    .onTriggered = &RuntimeActions::onScalarDisplayTriggered,
                },
            .booleanTest =
                {
                    .userData = this,
                    .onTriggered = &RuntimeActions::onBooleanTestTriggered,
                },
        };

        // Build and validate the fixed application map.
        auto map = Action::Map::create(Settings::actionMap(callbacks));
        if(!map.ok())
        {
            return Status::Types::Result<void>::failure(map.status());
        }

        // Inspect programmer-defined bindings for the live monitor labels.
        auto profile = map.value().makeDefaultProfile();
        if(!profile.ok())
        {
            return Status::Types::Result<void>::failure(profile.status());
        }

        map_ = std::move(map).value();
        scalarTestAction_ = map_.findAction("test.scalar").value_or(Action::Types::ActionId{});
        booleanTestAction_ = map_.findAction("test.boolean").value_or(Action::Types::ActionId{});
        if(!scalarTestAction_.isValid() || !booleanTestAction_.isValid())
        {
            return Status::Types::Result<void>::failure(Status::Types::Status(Status::Types::Code::NotFound));
        }
        for(const Action::Types::Binding::Info &binding : profile.value().bindings())
        {
            if(binding.definition.actionKey == "test.boolean")
            {
                booleanBindingLabel_ = bindingControlLabel(binding.definition.source);
            }
            else if(binding.definition.actionKey == "test.scalar")
            {
                scalarBindingLabel_ = bindingControlLabel(binding.definition.source);
            }
        }
        return Status::Types::Result<void>::success();
    }

    const Action::Map &RuntimeActions::map() const noexcept
    {
        return map_;
    }

    bool RuntimeActions::takeBindingReportRequest() noexcept
    {
        const bool requested = bindingReportRequested_;
        bindingReportRequested_ = false;
        return requested;
    }

    bool RuntimeActions::takeBooleanRebindRequest() noexcept
    {
        const bool requested = booleanRebindRequested_;
        booleanRebindRequested_ = false;
        return requested;
    }

    bool RuntimeActions::takeScalarRebindRequest() noexcept
    {
        const bool requested = scalarRebindRequested_;
        scalarRebindRequested_ = false;
        return requested;
    }

    Status::Types::Result<void> RuntimeActions::startBooleanRebind(
        Action::Processor &processor,
        const Input::Types::Frame &baseline,
        Action::Types::UpdateScope scope)
    {
        if(bindingCapture_.has_value())
        {
            return Status::Types::Result<void>::failure(Status::Types::Status(Status::Types::Code::ResourceBusy));
        }

        Action::Types::Binding::CaptureOptions options{};
        options.mode = Action::Types::Binding::CaptureMode::Chord;
        options.timeout = Action::Types::Seconds{15.0F};

        auto capture = Action::BindingCapture::create(baseline, scope, options);
        if(!capture.ok())
        {
            return Status::Types::Result<void>::failure(capture.status());
        }
        const auto contextStatus = processor.setBindingCaptureActive(true);
        if(!contextStatus.ok())
        {
            return Status::Types::Result<void>::failure(contextStatus.status());
        }

        bindingCapture_.emplace(std::move(capture).value());
        bindingCaptureIsScalar_ = false;
        Logger::info(LogArea::Runtime, "Boolean test rebind started; press a key or button and release it to finish");
        return Status::Types::Result<void>::success();
    }

    Status::Types::Result<void> RuntimeActions::startScalarRebind(
        Action::Processor &processor,
        const Input::Types::Frame &baseline,
        Action::Types::UpdateScope scope)
    {
        if(bindingCapture_.has_value())
        {
            return Status::Types::Result<void>::failure(Status::Types::Status(Status::Types::Code::ResourceBusy));
        }

        Action::Types::Binding::CaptureOptions options{};
        options.mode = Action::Types::Binding::CaptureMode::Numeric;
        options.timeout = Action::Types::Seconds{15.0F};
        options.excludedControlCategories = Input::Types::ControlCategory::Sensor;

        auto capture = Action::BindingCapture::create(baseline, scope, options);
        if(!capture.ok())
        {
            return Status::Types::Result<void>::failure(capture.status());
        }
        const auto contextStatus = processor.setBindingCaptureActive(true);
        if(!contextStatus.ok())
        {
            return Status::Types::Result<void>::failure(contextStatus.status());
        }

        bindingCapture_.emplace(std::move(capture).value());
        bindingCaptureIsScalar_ = true;
        Logger::info(LogArea::Runtime, "Scalar test rebind started; move a nonsensor numeric control to finish");
        return Status::Types::Result<void>::success();
    }

    Status::Types::Result<void> RuntimeActions::updateBindingCapture(
        Action::Processor &processor,
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Action::Types::Seconds elapsed,
        Action::Types::UpdateScope scope)
    {
        if(!bindingCapture_.has_value())
        {
            return Status::Types::Result<void>::success();
        }
        const auto clearCapture = [&processor, this]
        {
            bindingCapture_.reset();
            bindingCaptureIsScalar_ = false;
            return processor.setBindingCaptureActive(false);
        };

        const auto capture = bindingCapture_->update(frame, devices, elapsed, scope);
        if(!capture.ok())
        {
            const auto contextStatus = clearCapture();
            return Status::Types::Result<void>::failure(contextStatus.ok() ? capture.status() : contextStatus.status());
        }

        switch(capture.value())
        {
        case Action::Types::Binding::CaptureState::Captured:
        {
            const Action::Types::Binding::Captured *captured = bindingCapture_->result();
            if(captured == nullptr)
            {
                const auto contextStatus = clearCapture();
                return Status::Types::Result<void>::failure(
                    contextStatus.ok() ? Status::Types::Status(Status::Types::Code::InvalidArgument) : contextStatus.status());
            }
            if(bindingCaptureIsScalar_)
            {
                const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured->source);
                if(value == nullptr)
                {
                    const auto contextStatus = clearCapture();
                    return Status::Types::Result<void>::failure(
                        contextStatus.ok() ? Status::Types::Status(Status::Types::Code::InvalidArgument) : contextStatus.status());
                }
                Action::Types::Binding::Definition definition{
                    .actionKey = "test.scalar",
                    .source =
                        Action::Types::Binding::Value{
                            .control = value->control,
                            .sourceComponent = value->component,
                        },
                };
                const auto bindStatus = processor.bind(std::move(definition), Action::Types::Binding::EditMode::Replace);
                if(!bindStatus.ok())
                {
                    const auto contextStatus = clearCapture();
                    return Status::Types::Result<void>::failure(contextStatus.ok() ? bindStatus.status() : contextStatus.status());
                }
                scalarBindingLabel_ = capturedControlLabel(*captured);
            }
            else
            {
                const auto *chord = std::get_if<Action::Types::Binding::CapturedChord>(&captured->source);
                if(chord == nullptr)
                {
                    const auto contextStatus = clearCapture();
                    return Status::Types::Result<void>::failure(
                        contextStatus.ok() ? Status::Types::Status(Status::Types::Code::InvalidArgument) : contextStatus.status());
                }
                Action::Types::Binding::Definition definition{
                    .actionKey = "test.boolean",
                    .source = Action::Types::Binding::Chord{.controls = chord->controls, .gesture = Action::Types::Binding::Press{}},
                };
                const auto bindStatus = processor.bind(std::move(definition), Action::Types::Binding::EditMode::Replace);
                if(!bindStatus.ok())
                {
                    const auto contextStatus = clearCapture();
                    return Status::Types::Result<void>::failure(contextStatus.ok() ? bindStatus.status() : contextStatus.status());
                }
                booleanBindingLabel_ = capturedControlLabel(*captured);
            }
            const std::string_view target = bindingCaptureIsScalar_ ? "Scalar" : "Boolean";
            Logger::info(
                LogArea::Runtime,
                "{} test binding updated: {}",
                target,
                bindingCaptureIsScalar_ ? scalarBindingLabel_ : booleanBindingLabel_);
            const auto contextStatus = clearCapture();
            if(!contextStatus.ok())
            {
                return Status::Types::Result<void>::failure(contextStatus.status());
            }
            break;
        }
        case Action::Types::Binding::CaptureState::LimitReached:
        case Action::Types::Binding::CaptureState::Interrupted:
        case Action::Types::Binding::CaptureState::Cancelled:
        case Action::Types::Binding::CaptureState::TimedOut:
            Logger::warn(LogArea::Runtime, "{} test rebind ended without a new binding", bindingCaptureIsScalar_ ? "Scalar" : "Boolean");
            if(const auto contextStatus = clearCapture(); !contextStatus.ok())
            {
                return Status::Types::Result<void>::failure(contextStatus.status());
            }
            break;
        case Action::Types::Binding::CaptureState::Waiting:
        case Action::Types::Binding::CaptureState::Collecting:
        case Action::Types::Binding::CaptureState::Resynchronizing:
            break;
        }

        return Status::Types::Result<void>::success();
    }

    bool RuntimeActions::bindingCaptureActive() const noexcept
    {
        return bindingCapture_.has_value();
    }

    bool RuntimeActions::takeScalarDisplayRequest() noexcept
    {
        const bool requested = scalarDisplayRequested_;
        scalarDisplayRequested_ = false;
        return requested;
    }

    std::optional<float> RuntimeActions::scalarTestValue(const Action::Processor &processor) const noexcept
    {
        const Action::Types::ActionState *state = processor.state(scalarTestAction_);
        if(state == nullptr)
        {
            return std::nullopt;
        }

        const float *value = std::get_if<float>(&state->value);
        return value == nullptr ? std::nullopt : std::optional<float>{*value};
    }

    std::optional<bool> RuntimeActions::booleanTestValue(const Action::Processor &processor) const noexcept
    {
        const Action::Types::ActionState *state = processor.state(booleanTestAction_);
        return state == nullptr ? std::nullopt : std::optional<bool>{state->active};
    }

    std::optional<Action::Types::Binding::TriggerKind> RuntimeActions::lastBooleanTrigger() const noexcept
    {
        return lastBooleanTrigger_;
    }

    std::string RuntimeActions::scalarMonitorMessage(const Action::Processor &processor) const
    {
        const auto value = scalarTestValue(processor);
        std::string message = value.has_value() ? std::format("Scalar value: {:.3f}", *value) : "Scalar value: unavailable";
        const auto booleanValue = booleanTestValue(processor);
        message.append(
            booleanValue.has_value() ? std::format("\nBoolean value: {}", *booleanValue ? "true" : "false") : "\nBoolean value: unavailable");
        if(const auto trigger = lastBooleanTrigger(); trigger.has_value())
        {
            message.append(std::format("\nBoolean action triggered: {} ({} times)", triggerName(*trigger), booleanTriggerCount_));
        }
        else
        {
            message.append("\nBoolean action triggered: not yet");
        }
        message.append(std::format("\nScalar bound to: {}\nBoolean bound to: {}", scalarBindingLabel_, booleanBindingLabel_));
        if(bindingCapture_.has_value())
        {
            message.append(
                bindingCaptureIsScalar_ ? "\n\nRebinding Scalar: move a nonsensor numeric control."
                                        : "\n\nRebinding Boolean: press and release a key or button.");
        }
        else
        {
            message.append("\n\nF1 rebinds Boolean. F2 rebinds Scalar. F3 toggles this monitor.");
        }
        return message;
    }

    std::span<const Action::Types::Binding::Info> RuntimeActions::bindings(const Action::Processor &processor) const noexcept
    {
        return processor.profile().bindings();
    }

} // namespace GameWIP::Game::Runtime
