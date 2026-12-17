/// @file processor_values.cpp
/// @brief Maps bound values and refreshes aggregate action state.
#include "action/internal/processor_helpers.h"

#include "action/internal/helpers/action_helpers.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>
#include <variant>

namespace GameWIP::Action::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Code;

        // Numeric safety and shaping
        [[nodiscard]] float finiteFloat(double value) noexcept
        {
            if(std::isnan(value))
            {
                return 0.0F;
            }

            constexpr double maximum = static_cast<double>(std::numeric_limits<float>::max());
            return static_cast<float>(std::clamp(value, -maximum, maximum));
        }

        [[nodiscard]] float deadzoneScalar(double value, const Types::Binding::ValueSettings &settings) noexcept
        {
            const double magnitude = std::abs(value);
            if(settings.deadzone != Types::Binding::DeadzoneMode::None && magnitude <= static_cast<double>(settings.innerDeadzone))
            {
                return 0.0F;
            }

            double output = value;
            if(settings.deadzone != Types::Binding::DeadzoneMode::None)
            {
                const double normalized = std::clamp(
                    (magnitude - static_cast<double>(settings.innerDeadzone)) /
                        (static_cast<double>(settings.outerDeadzone) - static_cast<double>(settings.innerDeadzone)),
                    0.0,
                    1.0);
                output = std::copysign(std::pow(normalized, settings.curveExponent), value);
            }
            else
            {
                output = std::copysign(std::pow(magnitude, settings.curveExponent), value);
            }

            return finiteFloat((settings.invert ? -output : output) * static_cast<double>(settings.scale));
        }

        // Device combination
        [[nodiscard]] float digitalContribution(float scale, const Types::Binding::ValueSettings &settings) noexcept
        {
            const double signedScale = settings.invert ? -static_cast<double>(scale) : static_cast<double>(scale);
            return finiteFloat(signedScale * static_cast<double>(settings.scale));
        }

        void addComponent(float &scalar, Types::Vector2 &vector, Types::ActionComponent target, float value) noexcept
        {
            if(target == Types::ActionComponent::Scalar)
            {
                scalar = finiteFloat(static_cast<double>(scalar) + static_cast<double>(value));
            }
            else if(target == Types::ActionComponent::X)
            {
                vector.x = finiteFloat(static_cast<double>(vector.x) + static_cast<double>(value));
            }
            else if(target == Types::ActionComponent::Y)
            {
                vector.y = finiteFloat(static_cast<double>(vector.y) + static_cast<double>(value));
            }
        }

        [[nodiscard]] double actionMagnitude(float scalar) noexcept
        {
            return std::abs(static_cast<double>(scalar));
        }

        [[nodiscard]] double actionMagnitude(Types::Vector2 vector) noexcept
        {
            return std::hypot(static_cast<double>(vector.x), static_cast<double>(vector.y));
        }
    } // namespace

    // ------------------------------------------------------------
    // Numeric value mapping
    // ------------------------------------------------------------

    [[nodiscard]] std::optional<float> processNumericComponent(
        const Input::Types::Value &value,
        std::uint8_t component,
        const Types::Binding::ValueSettings &settings) noexcept
    {
        if(settings.deadzone == Types::Binding::DeadzoneMode::Radial)
        {
            const std::optional<double> x = Helpers::numericComponent(value, 0);
            const std::optional<double> y = Helpers::numericComponent(value, 1);
            if(x.has_value() && y.has_value())
            {
                if(!std::isfinite(*x) || !std::isfinite(*y) || component >= 2)
                {
                    return std::nullopt;
                }

                const double maximumComponent = std::max(std::abs(*x), std::abs(*y));
                double outputX = 0.0;
                double outputY = 0.0;
                if(maximumComponent > 0.0)
                {
                    const double unitX = *x / maximumComponent;
                    const double unitY = *y / maximumComponent;
                    const double unitLength = std::hypot(unitX, unitY);
                    const double outerDeadzone = static_cast<double>(settings.outerDeadzone);
                    const double innerDeadzone = static_cast<double>(settings.innerDeadzone);
                    const double length = maximumComponent >= outerDeadzone ? outerDeadzone : maximumComponent * unitLength;
                    if(length > innerDeadzone)
                    {
                        const double magnitude = std::clamp((length - innerDeadzone) / (outerDeadzone - innerDeadzone), 0.0, 1.0);
                        const double curvedMagnitude = std::pow(magnitude, settings.curveExponent);
                        outputX = (unitX / unitLength) * curvedMagnitude;
                        outputY = (unitY / unitLength) * curvedMagnitude;
                    }
                }

                const double result = component == 0 ? outputX : outputY;
                return finiteFloat((settings.invert ? -result : result) * static_cast<double>(settings.scale));
            }
        }

        const std::optional<double> raw = Helpers::numericComponent(value, component);
        if(!raw.has_value() || !std::isfinite(*raw))
        {
            return std::nullopt;
        }
        return deadzoneScalar(*raw, settings);
    }

    // ------------------------------------------------------------
    // Action value aggregation
    // ------------------------------------------------------------

    [[nodiscard]] std::optional<std::size_t> actionIndex(const ProcessorState &state, std::string_view key) noexcept
    {
        return Helpers::actionIndex(*state.map, key);
    }

    [[nodiscard]] std::optional<std::size_t> contextIndex(const ProcessorState &state, std::string_view key) noexcept
    {
        return Helpers::contextIndex(*state.map, key);
    }

    void refreshAction(ProcessorState &state, std::size_t actionPosition, const ValueCause *cause)
    {
        Types::ActionState &current = state.actions[actionPosition];
        const Types::ActionState previous = current;
        const ActionDefinition &action = state.map->definition.actions[actionPosition];
        bool held = false;
        bool valueKnown = false;
        Types::ActionValue nextValue{};
        double strongestMagnitude = -1.0;
        std::uint64_t newestSequence = 0;

        // Button actions combine active bindings with OR.
        if(action.kind == Types::ActionKind::Button)
        {
            for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
            {
                const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
                if(!info.enabled || info.definition.actionKey != action.key || state.bindings[bindingIndex].status != Types::Binding::Status::Ready)
                {
                    continue;
                }
                const auto context = contextIndex(state, info.definition.contextKey);
                if(!context.has_value() || !state.contexts[*context].effective)
                {
                    continue;
                }
                held |= std::any_of(
                    state.bindings[bindingIndex].devices.begin(),
                    state.bindings[bindingIndex].devices.end(),
                    [](const BindingDeviceRuntime &device)
                    {
                        return device.active;
                    });
            }
            nextValue = held;
            valueKnown = true;
        }
        // Raw Value actions expose the newest matching input value.
        else if(action.kind == Types::ActionKind::Value)
        {
            for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
            {
                const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
                if(!info.enabled || info.definition.actionKey != action.key || state.bindings[bindingIndex].status != Types::Binding::Status::Ready)
                {
                    continue;
                }
                const auto context = contextIndex(state, info.definition.contextKey);
                if(!context.has_value() || !state.contexts[*context].effective)
                {
                    continue;
                }
                for(const ResolvedControl &control : state.bindings[bindingIndex].controls)
                {
                    if(control.valueKnown && control.lastSequence >= newestSequence)
                    {
                        newestSequence = control.lastSequence;
                        nextValue = control.value;
                        valueKnown = true;
                    }
                }
            }
            held = valueKnown;
        }
        else if(action.kind == Types::ActionKind::Scalar || action.kind == Types::ActionKind::Vector2)
        {
            float strongestScalar = 0.0F;
            Types::Vector2 strongestVector{};

            // Sum each logical device's bindings before selecting its strongest contribution.
            for(std::size_t candidateBinding = 0; candidateBinding < state.bindings.size(); ++candidateBinding)
            {
                const Types::Binding::Info &candidateInfo = state.profileState->bindings[candidateBinding];
                if(candidateInfo.definition.actionKey != action.key || !candidateInfo.enabled)
                {
                    continue;
                }
                const auto candidateContext = contextIndex(state, candidateInfo.definition.contextKey);
                if(!candidateContext.has_value() || !state.contexts[*candidateContext].effective)
                {
                    continue;
                }

                for(const BindingDeviceRuntime &candidateDevice : state.bindings[candidateBinding].devices)
                {
                    bool previouslySeen = false;
                    for(std::size_t priorBinding = 0; priorBinding <= candidateBinding && !previouslySeen; ++priorBinding)
                    {
                        const Types::Binding::Info &priorInfo = state.profileState->bindings[priorBinding];
                        if(priorInfo.definition.actionKey != action.key || !priorInfo.enabled)
                        {
                            continue;
                        }
                        const std::size_t end = priorBinding == candidateBinding
                                                    ? static_cast<std::size_t>(&candidateDevice - state.bindings[candidateBinding].devices.data())
                                                    : state.bindings[priorBinding].devices.size();
                        for(std::size_t priorDevice = 0; priorDevice < end; ++priorDevice)
                        {
                            previouslySeen |= state.bindings[priorBinding].devices[priorDevice].device == candidateDevice.device;
                        }
                    }
                    if(previouslySeen)
                    {
                        continue;
                    }

                    float deviceScalar = 0.0F;
                    Types::Vector2 deviceVector{};
                    for(std::size_t bindingIndex = 0; bindingIndex < state.bindings.size(); ++bindingIndex)
                    {
                        const Types::Binding::Info &info = state.profileState->bindings[bindingIndex];
                        if(info.definition.actionKey != action.key || !info.enabled)
                        {
                            continue;
                        }
                        const auto context = contextIndex(state, info.definition.contextKey);
                        if(!context.has_value() || !state.contexts[*context].effective)
                        {
                            continue;
                        }
                        const BindingRuntime &binding = state.bindings[bindingIndex];
                        const BindingDeviceRuntime *device = deviceRuntime(binding, candidateDevice.device);
                        if(device == nullptr || binding.status != Types::Binding::Status::Ready)
                        {
                            continue;
                        }

                        if(const auto *chord = std::get_if<Types::Binding::Chord>(&info.definition.source); chord != nullptr)
                        {
                            held |= device->active;
                            if(device->active)
                            {
                                addComponent(deviceScalar, deviceVector, chord->target, digitalContribution(chord->scale, chord->settings));
                            }
                        }
                        else if(const auto *threshold = std::get_if<Types::Binding::Threshold>(&info.definition.source); threshold != nullptr)
                        {
                            held |= device->active;
                            if(device->active)
                            {
                                addComponent(
                                    deviceScalar,
                                    deviceVector,
                                    threshold->target,
                                    digitalContribution(threshold->scale, threshold->settings));
                            }
                        }
                        else if(const auto *value = std::get_if<Types::Binding::Value>(&info.definition.source); value != nullptr)
                        {
                            for(const ResolvedControl &control : binding.controls)
                            {
                                if(control.ref.device != candidateDevice.device || !control.valueKnown)
                                {
                                    continue;
                                }
                                const std::optional<float> component =
                                    processNumericComponent(control.value, value->sourceComponent, value->settings);
                                if(component.has_value())
                                {
                                    addComponent(deviceScalar, deviceVector, value->target, *component);
                                    valueKnown |= std::abs(*component) > 0.0F;
                                }
                            }
                        }
                    }

                    if(action.kind == Types::ActionKind::Scalar)
                    {
                        if(action.settings.clampValue)
                        {
                            deviceScalar = std::clamp(deviceScalar, -1.0F, 1.0F);
                        }
                        const double magnitude = actionMagnitude(deviceScalar);
                        if(magnitude > strongestMagnitude)
                        {
                            strongestMagnitude = magnitude;
                            strongestScalar = deviceScalar;
                        }
                    }
                    else
                    {
                        if(action.settings.clampValue)
                        {
                            deviceVector.x = std::clamp(deviceVector.x, -1.0F, 1.0F);
                            deviceVector.y = std::clamp(deviceVector.y, -1.0F, 1.0F);
                        }
                        if(action.settings.normalizeVector)
                        {
                            const double magnitude = actionMagnitude(deviceVector);
                            if(magnitude > 1.0)
                            {
                                deviceVector.x = static_cast<float>(static_cast<double>(deviceVector.x) / magnitude);
                                deviceVector.y = static_cast<float>(static_cast<double>(deviceVector.y) / magnitude);
                            }
                        }
                        const double magnitude = actionMagnitude(deviceVector);
                        if(magnitude > strongestMagnitude)
                        {
                            strongestMagnitude = magnitude;
                            strongestVector = deviceVector;
                        }
                    }
                }
            }

            if(action.kind == Types::ActionKind::Scalar)
            {
                nextValue = strongestScalar;
                held |= std::abs(strongestScalar) > action.settings.activationThreshold;
            }
            else
            {
                nextValue = strongestVector;
                held |= actionMagnitude(strongestVector) > static_cast<double>(action.settings.activationThreshold);
            }
            valueKnown = true;
        }

        if(!valueKnown)
        {
            nextValue = std::monostate{};
        }

        // Store the aggregate and publish its transitions.
        current.value = std::move(nextValue);
        current.active = held;
        current.activated |= !previous.active && current.active;
        current.deactivated |= previous.active && !current.active;

        // Notify value listeners before held-state listeners.
        if(previous.value != current.value && action.callbacks.onValueChanged != nullptr)
        {
            const ValueCause emptyCause{};
            const ValueCause &source = cause == nullptr ? emptyCause : *cause;
            action.callbacks.onValueChanged(
                action.callbacks.userData,
                Types::ValueChangeEvent{
                    .action = Types::ActionId{static_cast<std::uint32_t>(actionPosition + 1)},
                    .binding = source.binding,
                    .control = source.control,
                    .reporting = source.reporting,
                    .inputValue = source.inputValue,
                    .previousInputValue = source.previousInputValue,
                    .inputPreviousKnown = source.inputPreviousKnown,
                    .previousValue = previous.value,
                    .value = current.value,
                });
        }

        if(!previous.active && current.active && action.callbacks.onActivated != nullptr)
        {
            action.callbacks.onActivated(
                action.callbacks.userData,
                Types::StateEvent{.action = Types::ActionId{static_cast<std::uint32_t>(actionPosition + 1)}, .state = current});
        }
        else if(previous.active && !current.active && action.callbacks.onDeactivated != nullptr)
        {
            action.callbacks.onDeactivated(
                action.callbacks.userData,
                Types::StateEvent{.action = Types::ActionId{static_cast<std::uint32_t>(actionPosition + 1)}, .state = current});
        }
    }

    void refreshAllActions(ProcessorState &state)
    {
        for(std::size_t index = 0; index < state.actions.size(); ++index)
        {
            refreshAction(state, index);
        }
    }
} // namespace GameWIP::Action::Internal
