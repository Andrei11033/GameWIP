/// @file validation.cpp
/// @brief Validates Action maps, bindings, and their settings.

#include "action/internal/helpers/action_helpers.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>

namespace GameWIP::Action::Internal::Helpers
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        constexpr std::size_t kMaximumChordControls = 32;

        [[nodiscard]] bool validKey(std::string_view key) noexcept
        {
            return !key.empty() && key.find('\0') == std::string_view::npos;
        }

        [[nodiscard]] bool validDuration(Types::Seconds duration, bool allowZero = false) noexcept
        {
            return std::isfinite(duration.count()) && (allowZero ? duration.count() >= 0.0F : duration.count() > 0.0F);
        }

        [[nodiscard]] bool validGesture(const Types::Binding::Gesture &gestureValue) noexcept
        {
            return std::visit(
                [](const auto &gesture)
                {
                    using Gesture = std::decay_t<decltype(gesture)>;
                    if constexpr(std::is_same_v<Gesture, Types::Binding::Hold>)
                    {
                        return validDuration(gesture.duration);
                    }
                    else if constexpr(std::is_same_v<Gesture, Types::Binding::Tap>)
                    {
                        return gesture.count != 0 && validDuration(gesture.maximumDuration) && validDuration(gesture.maximumGap, true);
                    }
                    else if constexpr(std::is_same_v<Gesture, Types::Binding::Repeat>)
                    {
                        return validDuration(gesture.initialDelay, true) && validDuration(gesture.interval);
                    }
                    else
                    {
                        return true;
                    }
                },
                gestureValue);
        }

        [[nodiscard]] bool validValueSettings(const Types::Binding::ValueSettings &settings) noexcept
        {
            return settings.deadzone <= Types::Binding::DeadzoneMode::Radial && std::isfinite(settings.innerDeadzone) &&
                   std::isfinite(settings.outerDeadzone) && settings.innerDeadzone >= 0.0F && settings.outerDeadzone > settings.innerDeadzone &&
                   std::isfinite(settings.curveExponent) && settings.curveExponent > 0.0F && std::isfinite(settings.scale);
        }

        [[nodiscard]] bool validActionSettings(const Types::ActionSettings &settings) noexcept
        {
            return std::isfinite(settings.activationThreshold) && settings.activationThreshold >= 0.0F;
        }

        [[nodiscard]] bool validThreshold(const Types::Binding::AxisThreshold &threshold) noexcept
        {
            if(threshold.condition > Types::Binding::AxisCondition::OutsideRange || threshold.component >= 16 ||
               !std::isfinite(threshold.activationLow) || !std::isfinite(threshold.activationHigh) || !std::isfinite(threshold.releaseLow) ||
               !std::isfinite(threshold.releaseHigh))
            {
                return false;
            }

            switch(threshold.condition)
            {
            case Types::Binding::AxisCondition::Above:
                return threshold.releaseHigh <= threshold.activationHigh;
            case Types::Binding::AxisCondition::Below:
                return threshold.releaseLow >= threshold.activationLow;
            case Types::Binding::AxisCondition::WithinRange:
                return threshold.activationLow <= threshold.activationHigh && threshold.releaseLow <= threshold.activationLow &&
                       threshold.releaseHigh >= threshold.activationHigh && threshold.releaseLow <= threshold.releaseHigh;
            case Types::Binding::AxisCondition::OutsideRange:
                return threshold.activationLow <= threshold.activationHigh && threshold.releaseLow >= threshold.activationLow &&
                       threshold.releaseHigh <= threshold.activationHigh && threshold.releaseLow <= threshold.releaseHigh;
            }

            return false;
        }

        [[nodiscard]] bool validSelector(const Types::Binding::ControlSelector &selector) noexcept
        {
            constexpr std::uint8_t knownDeviceCategories = (1U << 7U) - 1U;
            const auto categories = static_cast<std::uint8_t>(selector.device.categories);
            const bool deviceValid =
                (!selector.device.persistentKey.has_value() ||
                 (!selector.device.persistentKey->empty() && selector.device.persistentKey->find('\0') == std::string::npos)) &&
                (!selector.device.origin.has_value() || *selector.device.origin <= Input::Types::DeviceOrigin::OperatingSystemService) &&
                (categories & static_cast<std::uint8_t>(~knownDeviceCategories)) == 0;
            const bool elementValid =
                (!selector.element.persistentKey.has_value() ||
                 (!selector.element.persistentKey->empty() && selector.element.persistentKey->find('\0') == std::string::npos)) &&
                (!selector.element.standard.has_value() || selector.element.standard->isValid()) &&
                (!selector.element.hid.has_value() || selector.element.hid->isValid()) &&
                (!selector.element.controlKind.has_value() || Input::Types::validControlKind(*selector.element.controlKind)) &&
                (!selector.element.valueKind.has_value() || *selector.element.valueKind <= Input::Types::ValueKind::Spatial) &&
                (!selector.element.reporting.has_value() || *selector.element.reporting <= Input::Types::ReportingMode::Relative) &&
                (selector.element.persistentKey.has_value() || selector.element.standard.has_value() || selector.element.hid.has_value() ||
                 selector.element.controlKind.has_value() || selector.element.valueKind.has_value() || selector.element.reporting.has_value());
            return deviceValid && elementValid;
        }

        [[nodiscard]] bool validActionKind(Types::ActionKind kind) noexcept
        {
            return kind <= Types::ActionKind::Text;
        }

        [[nodiscard]] bool validTriggerKind(Types::Binding::TriggerKind trigger) noexcept
        {
            return trigger <= Types::Binding::TriggerKind::Text;
        }

        [[nodiscard]] bool validComponent(Types::ActionComponent component) noexcept
        {
            return component <= Types::ActionComponent::Y;
        }

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }
    } // namespace

    // ------------------------------------------------------------
    // Map and profile lookup
    // ------------------------------------------------------------

    std::optional<std::size_t> actionIndex(const MapState &map, std::string_view key) noexcept
    {
        for(std::size_t index = 0; index < map.definition.actions.size(); ++index)
        {
            if(map.definition.actions[index].key == key)
            {
                return index;
            }
        }

        return std::nullopt;
    }

    std::optional<std::size_t> contextIndex(const MapState &map, std::string_view key) noexcept
    {
        for(std::size_t index = 0; index < map.definition.contexts.size(); ++index)
        {
            if(map.definition.contexts[index].key == key)
            {
                return index;
            }
        }

        return std::nullopt;
    }

    std::optional<std::size_t> bindingIndex(const ProfileState &profile, Types::Binding::Id id) noexcept
    {
        if(!id.isValid())
        {
            return std::nullopt;
        }

        for(std::size_t index = 0; index < profile.bindings.size(); ++index)
        {
            if(profile.bindings[index].id == id)
            {
                return index;
            }
        }

        return std::nullopt;
    }

    // ------------------------------------------------------------
    // Binding trigger policy
    // ------------------------------------------------------------

    bool triggerAllowed(const ActionDefinition &action, Types::Binding::TriggerKind trigger) noexcept
    {
        return action.allowedTriggers.empty() ||
               std::find(action.allowedTriggers.begin(), action.allowedTriggers.end(), trigger) != action.allowedTriggers.end();
    }

    Types::Binding::TriggerKind triggerKind(const Types::Binding::Gesture &gestureValue) noexcept
    {
        return std::visit(
            [](const auto &gesture)
            {
                using Gesture = std::decay_t<decltype(gesture)>;
                if constexpr(std::is_same_v<Gesture, Types::Binding::Press>)
                {
                    return Types::Binding::TriggerKind::Press;
                }
                else if constexpr(std::is_same_v<Gesture, Types::Binding::Release>)
                {
                    return Types::Binding::TriggerKind::Release;
                }
                else if constexpr(std::is_same_v<Gesture, Types::Binding::Hold>)
                {
                    return Types::Binding::TriggerKind::Hold;
                }
                else if constexpr(std::is_same_v<Gesture, Types::Binding::Tap>)
                {
                    return Types::Binding::TriggerKind::Tap;
                }
                else
                {
                    return Types::Binding::TriggerKind::Repeat;
                }
            },
            gestureValue);
    }

    // ------------------------------------------------------------
    // Map and binding validation
    // ------------------------------------------------------------

    GameWIP::Status::Types::Status validateMap(const MapDefinition &definition) noexcept
    {
        if(definition.contexts.empty() || definition.actions.empty() || definition.chordResolution > Types::Binding::ChordResolution::MostSpecific)
        {
            return failure(Code::InvalidArgument);
        }

        // Validate the declared contexts.
        for(std::size_t index = 0; index < definition.contexts.size(); ++index)
        {
            const ContextDefinition &context = definition.contexts[index];
            if(!validKey(context.key) || context.mode > Types::ContextMode::Exclusive)
            {
                return failure(Code::InvalidArgument);
            }
            for(std::size_t other = 0; other < index; ++other)
            {
                if(definition.contexts[other].key == context.key)
                {
                    return failure(Code::AlreadyExists);
                }
            }
        }

        // Validate actions and their allowed binding choices.
        for(std::size_t index = 0; index < definition.actions.size(); ++index)
        {
            const ActionDefinition &action = definition.actions[index];
            if(!validKey(action.key) || !validActionKind(action.kind) || !validActionSettings(action.settings))
            {
                return failure(Code::InvalidArgument);
            }
            for(std::size_t other = 0; other < index; ++other)
            {
                if(definition.actions[other].key == action.key)
                {
                    return failure(Code::AlreadyExists);
                }
            }

            for(std::size_t contextIndexValue = 0; contextIndexValue < action.allowedContexts.size(); ++contextIndexValue)
            {
                const std::string &key = action.allowedContexts[contextIndexValue];
                if(!validKey(key) || std::none_of(
                                         definition.contexts.begin(),
                                         definition.contexts.end(),
                                         [&key](const ContextDefinition &context)
                                         {
                                             return context.key == key;
                                         }))
                {
                    return failure(Code::NotFound);
                }
                if(std::find(action.allowedContexts.begin(), action.allowedContexts.begin() + static_cast<std::ptrdiff_t>(contextIndexValue), key) !=
                   action.allowedContexts.begin() + static_cast<std::ptrdiff_t>(contextIndexValue))
                {
                    return failure(Code::AlreadyExists);
                }
            }

            for(std::size_t triggerIndex = 0; triggerIndex < action.allowedTriggers.size(); ++triggerIndex)
            {
                const Types::Binding::TriggerKind trigger = action.allowedTriggers[triggerIndex];
                if(!validTriggerKind(trigger))
                {
                    return failure(Code::InvalidArgument);
                }
                if(std::find(action.allowedTriggers.begin(), action.allowedTriggers.begin() + static_cast<std::ptrdiff_t>(triggerIndex), trigger) !=
                   action.allowedTriggers.begin() + static_cast<std::ptrdiff_t>(triggerIndex))
                {
                    return failure(Code::AlreadyExists);
                }
            }
        }

        // Validate programmer-authored bindings.
        for(const Types::Binding::Definition &binding : definition.bindings)
        {
            if(const Status status = validateBinding(definition, binding); !status.ok())
            {
                return status;
            }
        }

        return Status{};
    }

    GameWIP::Status::Types::Status validateBinding(const MapState &map, const Types::Binding::Definition &binding) noexcept
    {
        return validateBinding(map.definition, binding);
    }

    GameWIP::Status::Types::Status validateBinding(const MapDefinition &definition, const Types::Binding::Definition &binding) noexcept
    {
        // Resolve the target action and context.
        if(!validKey(binding.actionKey) || !validKey(binding.contextKey))
        {
            return failure(Code::InvalidArgument);
        }

        const auto action = std::find_if(
            definition.actions.begin(),
            definition.actions.end(),
            [&binding](const ActionDefinition &candidate)
            {
                return candidate.key == binding.actionKey;
            });
        const auto context = std::find_if(
            definition.contexts.begin(),
            definition.contexts.end(),
            [&binding](const ContextDefinition &candidate)
            {
                return candidate.key == binding.contextKey;
            });
        if(action == definition.actions.end() || context == definition.contexts.end())
        {
            return failure(Code::NotFound);
        }

        if(!action->allowedContexts.empty() &&
           std::find(action->allowedContexts.begin(), action->allowedContexts.end(), binding.contextKey) == action->allowedContexts.end())
        {
            return failure(Code::Unsupported);
        }

        // Validate source settings and action compatibility.
        const Status status = std::visit(
            [&action = *action](const auto &source) -> Status
            {
                using Source = std::decay_t<decltype(source)>;
                if constexpr(std::is_same_v<Source, Types::Binding::Chord>)
                {
                    if(source.controls.empty() || source.controls.size() > kMaximumChordControls || !validGesture(source.gesture) ||
                       !std::isfinite(source.scale) || !validValueSettings(source.settings))
                    {
                        return failure(Code::InvalidArgument);
                    }
                    for(std::size_t index = 0; index < source.controls.size(); ++index)
                    {
                        if(!validSelector(source.controls[index]))
                        {
                            return failure(Code::InvalidArgument);
                        }
                        if(std::find(source.controls.begin(), source.controls.begin() + static_cast<std::ptrdiff_t>(index), source.controls[index]) !=
                           source.controls.begin() + static_cast<std::ptrdiff_t>(index))
                        {
                            return failure(Code::AlreadyExists);
                        }
                    }
                    if(action.kind == Types::ActionKind::Value || action.kind == Types::ActionKind::Text)
                    {
                        return failure(Code::Unsupported);
                    }
                    if(!validComponent(source.target) ||
                       (action.kind == Types::ActionKind::Scalar && source.target != Types::ActionComponent::Scalar) ||
                       (action.kind == Types::ActionKind::Vector2 && source.target == Types::ActionComponent::Scalar))
                    {
                        return failure(Code::InvalidArgument);
                    }
                    return Status{};
                }
                else if constexpr(std::is_same_v<Source, Types::Binding::Threshold>)
                {
                    if(!validSelector(source.control) || !validThreshold(source.threshold) || !validGesture(source.gesture) ||
                       !std::isfinite(source.scale) || !validValueSettings(source.settings) ||
                       (source.control.element.reporting.has_value() && *source.control.element.reporting != Input::Types::ReportingMode::Absolute) ||
                       (source.control.element.controlKind.has_value() && *source.control.element.controlKind != Input::Types::ControlKind::Axis))
                    {
                        return failure(Code::InvalidArgument);
                    }
                    if(action.kind == Types::ActionKind::Value || action.kind == Types::ActionKind::Text)
                    {
                        return failure(Code::Unsupported);
                    }
                    if(!validComponent(source.target) ||
                       (action.kind == Types::ActionKind::Scalar && source.target != Types::ActionComponent::Scalar) ||
                       (action.kind == Types::ActionKind::Vector2 && source.target == Types::ActionComponent::Scalar))
                    {
                        return failure(Code::InvalidArgument);
                    }
                    return Status{};
                }
                else if constexpr(std::is_same_v<Source, Types::Binding::Value>)
                {
                    if(!validSelector(source.control) || !validValueSettings(source.settings))
                    {
                        return failure(Code::InvalidArgument);
                    }
                    if(action.kind == Types::ActionKind::Button || action.kind == Types::ActionKind::Text)
                    {
                        return failure(Code::Unsupported);
                    }
                    if(!validComponent(source.target) ||
                       (action.kind == Types::ActionKind::Scalar && source.target != Types::ActionComponent::Scalar) ||
                       (action.kind == Types::ActionKind::Vector2 && source.target == Types::ActionComponent::Scalar))
                    {
                        return failure(Code::InvalidArgument);
                    }
                    return Status{};
                }
                else
                {
                    if(source.surface.has_value() && !source.surface->isValid())
                    {
                        return failure(Code::InvalidArgument);
                    }
                    return action.kind == Types::ActionKind::Text ? Status{} : failure(Code::Unsupported);
                }
            },
            binding.source);
        if(!status.ok())
        {
            return status;
        }

        // Enforce the action's trigger policy.
        Types::Binding::TriggerKind trigger = Types::Binding::TriggerKind::Text;
        if(const auto *chord = std::get_if<Types::Binding::Chord>(&binding.source); chord != nullptr)
        {
            trigger = triggerKind(chord->gesture);
        }
        else if(const auto *threshold = std::get_if<Types::Binding::Threshold>(&binding.source); threshold != nullptr)
        {
            trigger = triggerKind(threshold->gesture);
        }
        else if(std::holds_alternative<Types::Binding::Value>(binding.source))
        {
            trigger = Types::Binding::TriggerKind::ValueChanged;
        }

        return triggerAllowed(*action, trigger) ? Status{} : failure(Code::Unsupported);
    }

    // ------------------------------------------------------------
    // Compare chord selector sets
    // ------------------------------------------------------------

    bool isStrictChordSubset(const Types::Binding::Chord &subset, const Types::Binding::Chord &superset) noexcept
    {
        if(subset.controls.size() >= superset.controls.size())
        {
            return false;
        }

        return std::all_of(
            subset.controls.begin(),
            subset.controls.end(),
            [&superset](const Types::Binding::ControlSelector &control)
            {
                return std::find(superset.controls.begin(), superset.controls.end(), control) != superset.controls.end();
            });
    }

} // namespace GameWIP::Action::Internal::Helpers
