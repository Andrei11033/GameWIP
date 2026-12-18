/// @file action_bindings.cpp
/// @brief Formats and logs editable Action profile bindings.

#include "runtime/diagnostics/action_bindings.h"

#include "runtime/diagnostics/input/event_format.h"
#include "runtime/logging.h"

#include "logger/logging.h"
#include "logger/message_format.h"

#include <format>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

namespace GameWIP::Game::RuntimeDiagnostics
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace Format = GameWIP::Game::RuntimeDiagnostics::InputEventFormat;
    namespace Logger = GameWIP::Logger;
    using LogArea = GameWIP::Game::Logging::Area;

    namespace
    {
        namespace Binding = Action::Types::Binding;

        [[nodiscard]] std::string quoted(std::string_view value)
        {
            return std::format("{}", Logger::quoted(value));
        }

        void appendSeparator(std::string &text)
        {
            if(!text.empty())
            {
                text.append(", ");
            }
        }

        void appendQuotedField(std::string &text, std::string_view key, std::string_view value)
        {
            appendSeparator(text);
            text.append(key);
            text.push_back('=');
            text.append(quoted(value));
        }

        [[nodiscard]] std::string_view componentName(Action::Types::ActionComponent component) noexcept
        {
            using Component = Action::Types::ActionComponent;
            switch(component)
            {
            case Component::Scalar:
                return "scalar";
            case Component::X:
                return "x";
            case Component::Y:
                return "y";
            }
            return "unknown";
        }

        [[nodiscard]] std::string_view deadzoneName(Binding::DeadzoneMode mode) noexcept
        {
            using Mode = Binding::DeadzoneMode;
            switch(mode)
            {
            case Mode::None:
                return "none";
            case Mode::Axial:
                return "axial";
            case Mode::Radial:
                return "radial";
            }
            return "unknown";
        }

        [[nodiscard]] std::string_view axisConditionName(Binding::AxisCondition condition) noexcept
        {
            using Condition = Binding::AxisCondition;
            switch(condition)
            {
            case Condition::Above:
                return "above";
            case Condition::Below:
                return "below";
            case Condition::WithinRange:
                return "within_range";
            case Condition::OutsideRange:
                return "outside_range";
            }
            return "unknown";
        }

        [[nodiscard]] std::string_view controlKindName(Input::Types::ControlKind kind) noexcept
        {
            using Kind = Input::Types::ControlKind;
            switch(kind)
            {
            case Kind::Unknown:
                return "unknown";
            case Kind::Button:
                return "button";
            case Kind::Axis:
                return "axis";
            case Kind::Switch:
                return "switch";
            case Kind::HatSwitch:
                return "hat_switch";
            }
            return "unknown";
        }

        [[nodiscard]] std::string gestureDescription(const Binding::Gesture &gesture)
        {
            return std::visit(
                [](const auto &value)
                {
                    using Gesture = std::decay_t<decltype(value)>;
                    if constexpr(std::is_same_v<Gesture, Binding::Press>)
                    {
                        return std::string{"press"};
                    }
                    else if constexpr(std::is_same_v<Gesture, Binding::Release>)
                    {
                        return std::string{"release"};
                    }
                    else if constexpr(std::is_same_v<Gesture, Binding::Hold>)
                    {
                        return std::format("hold(duration={:.3f}s)", value.duration.count());
                    }
                    else if constexpr(std::is_same_v<Gesture, Binding::Tap>)
                    {
                        return std::format(
                            "tap(count={}, maximum_duration={:.3f}s, maximum_gap={:.3f}s)",
                            value.count,
                            value.maximumDuration.count(),
                            value.maximumGap.count());
                    }
                    else
                    {
                        return std::format("repeat(initial_delay={:.3f}s, interval={:.3f}s)", value.initialDelay.count(), value.interval.count());
                    }
                },
                gesture);
        }

        void appendValueSettings(std::string &text, const Binding::ValueSettings &settings)
        {
            text.append(
                std::format(
                    " settings{{deadzone={}, inner={}, outer={}, curve={}, scale={}, invert={}}}",
                    deadzoneName(settings.deadzone),
                    settings.innerDeadzone,
                    settings.outerDeadzone,
                    settings.curveExponent,
                    settings.scale,
                    settings.invert));
        }

        [[nodiscard]] std::string selectorDescription(const Binding::ControlSelector &selector)
        {
            std::string text = "control{";

            // Device identity and matching policy
            const Binding::DeviceSelector &device = selector.device;
            if(device.persistentKey.has_value())
            {
                appendQuotedField(text, "device_key", *device.persistentKey);
            }
            else
            {
                appendSeparator(text);
                text.append("device_key=null");
            }
            appendSeparator(text);
            text.append(std::format("origin={}", device.origin.has_value() ? Format::deviceOrigin(*device.origin) : "any"));
            appendSeparator(text);
            text.append(
                std::format(
                    "vendor={}, product={}",
                    device.vendorId.has_value() ? std::format("0x{:04X}", *device.vendorId) : "any",
                    device.productId.has_value() ? std::format("0x{:04X}", *device.productId) : "any"));
            appendSeparator(text);
            text.append(std::format("categories=0x{:02X}, single_device={}", static_cast<unsigned int>(device.categories), device.singleDevice));

            // Element identity and value filters
            const Binding::ElementSelector &element = selector.element;
            if(element.persistentKey.has_value())
            {
                appendQuotedField(text, "element_key", *element.persistentKey);
            }
            else
            {
                appendSeparator(text);
                text.append("element_key=null");
            }
            if(element.standard.has_value())
            {
                const Input::Types::StandardId id = *element.standard;
                const std::string name = Format::controlName(id);
                appendSeparator(text);
                text.append(std::format("standard={}({}:0x{:X})", quoted(name), Format::standardDomain(id.domain), id.code));
            }
            else
            {
                appendSeparator(text);
                text.append("standard=null");
            }
            if(element.hid.has_value())
            {
                const Input::Types::HidControlId &id = *element.hid;
                appendSeparator(text);
                text.append(std::format("hid=0x{:04X}:0x{:04X}:{}:{}:{}", id.usagePage, id.usage, id.collection, id.reportId, id.component));
            }
            else
            {
                appendSeparator(text);
                text.append("hid=null");
            }
            appendSeparator(text);
            text.append(
                std::format(
                    "control_kind={}, value_kind={}, reporting={}, single_control={}",
                    element.controlKind.has_value() ? controlKindName(*element.controlKind) : "any",
                    element.valueKind.has_value() ? Format::valueKind(*element.valueKind) : "any",
                    element.reporting.has_value() ? Format::reportingMode(*element.reporting) : "any",
                    element.singleControl));

            text.push_back('}');
            return text;
        }

        [[nodiscard]] std::string controlLabel(const Binding::ControlSelector &selector)
        {
            const Binding::ElementSelector &element = selector.element;
            if(element.standard.has_value())
            {
                return Format::controlName(*element.standard);
            }
            if(element.hid.has_value())
            {
                return Format::controlName(*element.hid);
            }
            if(element.persistentKey.has_value())
            {
                return quoted(*element.persistentKey);
            }
            return "unknown control";
        }

        [[nodiscard]] std::string sourceDescription(const Binding::Source &source)
        {
            return std::visit(
                [](const auto &value)
                {
                    using Source = std::decay_t<decltype(value)>;
                    std::string text;

                    if constexpr(std::is_same_v<Source, Binding::Chord>)
                    {
                        text.append(std::format("chord(gesture={}, controls=[", gestureDescription(value.gesture)));
                        for(const Binding::ControlSelector &control : value.controls)
                        {
                            if(text.back() != '[')
                            {
                                text.append(", ");
                            }
                            text.append(selectorDescription(control));
                        }
                        text.append(std::format("], target={}, scale={}", componentName(value.target), value.scale));
                        appendValueSettings(text, value.settings);
                        text.push_back(')');
                    }
                    else if constexpr(std::is_same_v<Source, Binding::Threshold>)
                    {
                        text.append(
                            std::format(
                                "threshold(control={}, component={}, condition={}, activation=[{}, {}], release=[{}, {}], gesture={}, target={}, "
                                "scale={}",
                                selectorDescription(value.control),
                                value.threshold.component,
                                axisConditionName(value.threshold.condition),
                                value.threshold.activationLow,
                                value.threshold.activationHigh,
                                value.threshold.releaseLow,
                                value.threshold.releaseHigh,
                                gestureDescription(value.gesture),
                                componentName(value.target),
                                value.scale));
                        appendValueSettings(text, value.settings);
                        text.push_back(')');
                    }
                    else if constexpr(std::is_same_v<Source, Binding::Value>)
                    {
                        text.append(
                            std::format(
                                "value(control={}, component={}, target={}",
                                selectorDescription(value.control),
                                value.sourceComponent,
                                componentName(value.target)));
                        appendValueSettings(text, value.settings);
                        text.push_back(')');
                    }
                    else
                    {
                        text = value.surface.has_value() ? std::format("text(surface={})", value.surface->value) : "text(surface=any)";
                    }

                    return text;
                },
                source);
        }

        [[nodiscard]] std::string sourceSummary(const Binding::Source &source)
        {
            return std::visit(
                [](const auto &value)
                {
                    using Source = std::decay_t<decltype(value)>;

                    if constexpr(std::is_same_v<Source, Binding::Chord>)
                    {
                        std::string text = gestureDescription(value.gesture);
                        text.append(" [");
                        for(const Binding::ControlSelector &control : value.controls)
                        {
                            if(text.back() != '[')
                            {
                                text.append(" + ");
                            }
                            text.append(controlLabel(control));
                        }
                        text.push_back(']');
                        return text;
                    }
                    else if constexpr(std::is_same_v<Source, Binding::Threshold>)
                    {
                        return std::format(
                            "{} threshold (component {}, {})",
                            controlLabel(value.control),
                            value.threshold.component,
                            axisConditionName(value.threshold.condition));
                    }
                    else if constexpr(std::is_same_v<Source, Binding::Value>)
                    {
                        return std::format("{} component {} -> {}", controlLabel(value.control), value.sourceComponent, componentName(value.target));
                    }
                    else
                    {
                        return value.surface.has_value() ? std::format("text on surface {}", value.surface->value) : "text on any surface";
                    }
                },
                source);
        }

        [[nodiscard]] std::string capturedSummary(const Binding::Captured &captured)
        {
            if(const auto *chord = std::get_if<Binding::CapturedChord>(&captured.source); chord != nullptr)
            {
                std::string text;
                for(const Binding::ControlSelector &control : chord->controls)
                {
                    if(!text.empty())
                    {
                        text.append(" + ");
                    }
                    text.append(controlLabel(control));
                }
                return text.empty() ? "no controls" : text;
            }

            const Binding::CapturedValue &value = std::get<Binding::CapturedValue>(captured.source);
            return std::format("{} component {} ({})", controlLabel(value.control), value.component, Format::reportingMode(value.reporting));
        }

        [[nodiscard]] std::string_view sourceKind(const Binding::Source &source) noexcept
        {
            if(std::holds_alternative<Binding::Chord>(source))
            {
                return "chord";
            }
            if(std::holds_alternative<Binding::Threshold>(source))
            {
                return "threshold";
            }
            if(std::holds_alternative<Binding::Value>(source))
            {
                return "value";
            }
            return "text";
        }
    } // namespace

    void logActionBindings(std::span<const Action::Types::Binding::Info> bindings)
    {
        if(!Logger::shouldLog(Logger::Types::Level::Debug, LogArea::Runtime))
        {
            return;
        }

        Logger::debug(LogArea::Runtime, Logger::record().field("binding_count", bindings.size()), "Action profile bindings");

        // Emit each editable definition as one readable, complete record.
        for(const Action::Types::Binding::Info &binding : bindings)
        {
            const std::string source = sourceDescription(binding.definition.source);
            Logger::debug(
                LogArea::Runtime,
                Logger::record()
                    .field("binding_id", binding.id.value)
                    .field("action", binding.definition.actionKey)
                    .field("context", binding.definition.contextKey)
                    .field("enabled", binding.enabled)
                    .field("source_kind", sourceKind(binding.definition.source)),
                "Binding #{}: {}",
                Logger::number(binding.id.value),
                source);
        }
    }

    void logCapturedActionControl(const Action::Types::Binding::Captured &captured)
    {
        if(!Logger::shouldLog(Logger::Types::Level::Info, LogArea::Runtime))
        {
            return;
        }

        const std::string source = capturedSummary(captured);
        Logger::info(LogArea::Runtime, "Captured input: {}", source);
    }

    void logAppliedActionBinding(const Action::Types::Binding::Info &binding, std::string_view editMode, std::size_t removedBindingCount)
    {
        if(!Logger::shouldLog(Logger::Types::Level::Info, LogArea::Runtime))
        {
            return;
        }

        const std::string source = sourceSummary(binding.definition.source);
        Logger::info(
            LogArea::Runtime,
            Logger::record()
                .field("binding_id", binding.id.value)
                .field("action", binding.definition.actionKey)
                .field("context", binding.definition.contextKey)
                .field("edit_mode", editMode)
                .field("removed_bindings", removedBindingCount)
                .field("source_kind", sourceKind(binding.definition.source)),
            "Bound {} to {}",
            source,
            binding.definition.actionKey);
    }
} // namespace GameWIP::Game::RuntimeDiagnostics
