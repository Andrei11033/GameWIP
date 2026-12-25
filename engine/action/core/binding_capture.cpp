/// @file binding_capture.cpp
/// @brief Captures persistent selectors from logical Input events.

#include "action/action.h"

#include "action/internal/action_state.h"
#include "action/internal/helpers/action_helpers.h"
#include "input/query.h"
#include "status/result.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <new>
#include <utility>

namespace GameWIP::Action
{
    namespace Helpers = Internal::Helpers;

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Result;
        using GameWIP::Status::Types::Status;

        using CaptureMode = Internal::BindingCaptureMode;
        using CapturedAxis = Internal::CapturedAxisRuntime;
        using CapturedControl = Internal::CapturedControlRuntime;
        constexpr std::size_t kMaximumChordControls = 32;
        constexpr std::size_t kUnassignedSelector = kMaximumChordControls;

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }

        void releaseCandidateStorage(Internal::BindingCaptureState &state) noexcept;

        // ------------------------------------------------------------
        // Value observation and normalization
        // ------------------------------------------------------------

        struct ValueObservation
        {
            const Input::Types::Value *value = nullptr;
            const Input::Types::Value *previousValue = nullptr;
            bool previousKnown = false;
            Input::Types::ReportingMode reporting = Input::Types::ReportingMode::Absolute;
        };

        struct AxisScale
        {
            double center = 0.0;
            double scale = 0.0;
            bool calibrated = false;
        };

        [[nodiscard]] std::optional<double> scalarValue(const Input::Types::Scalar &value) noexcept
        {
            return std::visit(
                [](const auto &sample) -> std::optional<double>
                {
                    const double converted = static_cast<double>(sample);
                    return std::isfinite(converted) ? std::optional<double>{converted} : std::nullopt;
                },
                value);
        }

        [[nodiscard]] std::optional<double> neutralValue(const Input::Types::NumericInfo &numeric) noexcept
        {
            return numeric.neutral.has_value() ? scalarValue(*numeric.neutral) : std::nullopt;
        }

        [[nodiscard]] std::optional<double> minimumValue(const Input::Types::NumericInfo &numeric) noexcept
        {
            return numeric.minimum.has_value() ? scalarValue(*numeric.minimum) : std::nullopt;
        }

        [[nodiscard]] std::optional<double> maximumValue(const Input::Types::NumericInfo &numeric) noexcept
        {
            return numeric.maximum.has_value() ? scalarValue(*numeric.maximum) : std::nullopt;
        }

        [[nodiscard]] std::optional<ValueObservation> valueObservation(
            const Input::Types::Event &event,
            Input::Types::ReportingMode elementReporting) noexcept
        {
            if(event.kind == Input::Types::EventKind::ElementChanged)
            {
                const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data);
                if(element == nullptr)
                {
                    return std::nullopt;
                }

                return ValueObservation{
                    .value = &element->value,
                    .previousValue = &element->previousValue,
                    .previousKnown = element->previousKnown,
                    .reporting = elementReporting,
                };
            }
            if(event.kind == Input::Types::EventKind::ControlValueChanged)
            {
                const auto *control = std::get_if<Input::Types::ControlValueEvent>(&event.data);
                if(control == nullptr || control->validity != Input::Types::ValueValidity::Valid)
                {
                    return std::nullopt;
                }

                return ValueObservation{
                    .value = &control->value,
                    .previousValue = &control->previousValue,
                    .previousKnown = control->previousKnown,
                    .reporting = control->reporting,
                };
            }
            return std::nullopt;
        }

        [[nodiscard]] std::optional<double> componentValue(const Input::Types::Value &value, std::uint8_t component) noexcept
        {
            const std::optional<double> sample = Helpers::numericComponent(value, component);
            return sample.has_value() && std::isfinite(*sample) ? sample : std::nullopt;
        }

        [[nodiscard]] const Input::Types::ComponentInfo *componentInfo(const Input::Types::ElementInfo &element, std::uint8_t component) noexcept
        {
            if(component >= element.components.size() || element.components[component].index != component)
            {
                return nullptr;
            }
            return &element.components[component];
        }

        [[nodiscard]] AxisScale axisScale(const Input::Types::NumericInfo *numeric, double fallbackCenter) noexcept
        {
            if(numeric == nullptr)
            {
                return {.center = fallbackCenter};
            }

            // Logical normalized values use their standard neutral and range.
            if(numeric->normalization == Input::Types::NormalizationMode::Bipolar)
            {
                return {.center = 0.0, .scale = 1.0, .calibrated = true};
            }
            if(numeric->normalization == Input::Types::NormalizationMode::Unipolar)
            {
                double center = 0.0;
                const std::optional<double> minimum = minimumValue(*numeric);
                const std::optional<double> maximum = maximumValue(*numeric);
                const std::optional<double> neutral = neutralValue(*numeric);
                if(minimum.has_value() && maximum.has_value() && neutral.has_value() && *maximum > *minimum)
                {
                    center = (*neutral - *minimum) / (*maximum - *minimum);
                }
                return {.center = center, .scale = std::max(center, 1.0 - center), .calibrated = true};
            }

            // Source-scale values use the descriptor range when it is available.
            const std::optional<double> minimum = minimumValue(*numeric);
            const std::optional<double> maximum = maximumValue(*numeric);
            if(minimum.has_value() && maximum.has_value() && *maximum > *minimum)
            {
                const std::optional<double> neutral = neutralValue(*numeric);
                const double center = neutral.value_or((*minimum + *maximum) * 0.5);
                const double scale = std::max(center - *minimum, *maximum - center);
                if(std::isfinite(center) && std::isfinite(scale) && scale > 0.0)
                {
                    return {.center = center, .scale = scale, .calibrated = true};
                }
            }

            return {.center = fallbackCenter};
        }

        [[nodiscard]] double movementMagnitude(double value, const AxisScale &scale) noexcept
        {
            const double movement = std::abs(value - scale.center);
            if(scale.calibrated)
            {
                return std::clamp(movement / scale.scale, 0.0, 1.0);
            }
            return movement;
        }

        // ------------------------------------------------------------
        // Capture filters and selector construction
        // ------------------------------------------------------------

        [[nodiscard]] bool isSwitch(const Input::Types::ElementInfo &element) noexcept
        {
            return element.controlKind == Input::Types::ControlKind::Switch || element.controlKind == Input::Types::ControlKind::HatSwitch;
        }

        [[nodiscard]] bool isNeutralSwitchValue(const Input::Types::ElementInfo &element, const Input::Types::Value &value) noexcept
        {
            const Input::Types::ComponentInfo *component = componentInfo(element, 0);
            const std::optional<double> neutral = component == nullptr ? std::nullopt : neutralValue(component->numeric);
            const std::optional<double> current = componentValue(value, 0);
            return neutral.has_value() && current.has_value() && *neutral == *current;
        }

        [[nodiscard]] bool matchesCaptureFilter(
            const Types::Binding::CaptureOptions &options,
            const Input::Types::DeviceInfo &device,
            const Input::Types::ElementInfo &element)
        {
            const std::size_t componentCount = element.components.empty() ? Input::Types::componentCount(element.kind) : element.components.size();
            return device.connected && Input::Query::matches(device, Helpers::inputSelector(options.device)) &&
                   (!options.controlKind.has_value() || element.controlKind == *options.controlKind) &&
                   (element.categories & options.excludedControlCategories) == Input::Types::ControlCategory::None &&
                   (!options.reporting.has_value() || element.reporting == *options.reporting) &&
                   (!options.componentCount.has_value() || componentCount == *options.componentCount);
        }

        [[nodiscard]] bool semanticStandard(const Input::Types::ElementInfo &element) noexcept
        {
            return element.identity.standard.has_value() && element.identity.standard->isValid() &&
                   !Input::Types::isGenericStandardId(*element.identity.standard);
        }

        [[nodiscard]] bool hasDeviceCriteria(const Types::Binding::DeviceSelector &selector) noexcept
        {
            return selector.persistentKey.has_value() || selector.origin.has_value() || selector.vendorId.has_value() ||
                   selector.productId.has_value() || selector.categories != Input::Types::DeviceCategory::None || selector.singleDevice;
        }

        [[nodiscard]] Types::Binding::Status mergeStatus(Types::Binding::Status left, Types::Binding::Status right) noexcept
        {
            if(left == Types::Binding::Status::Ambiguous || right == Types::Binding::Status::Ambiguous)
            {
                return Types::Binding::Status::Ambiguous;
            }
            if(left == Types::Binding::Status::WeakIdentity || right == Types::Binding::Status::WeakIdentity)
            {
                return Types::Binding::Status::WeakIdentity;
            }
            return Types::Binding::Status::Ready;
        }

        [[nodiscard]] Types::Binding::ControlSelector makeSelector(
            const Types::Binding::CaptureOptions &options,
            const Input::Types::DeviceInfo &device,
            const Input::Types::ElementInfo &element,
            Types::Binding::Status &status)
        {
            Types::Binding::DeviceSelector deviceSelector = options.device;
            const bool standardIsPortable = semanticStandard(element);
            const bool deviceScopeRequested = hasDeviceCriteria(options.device);
            const bool deviceLocalIdentity = !standardIsPortable;

            // Semantic controls are reusable across devices unless capture was explicitly scoped.
            if(deviceLocalIdentity)
            {
                if(!deviceSelector.persistentKey.has_value() && !device.persistentKey.empty())
                {
                    deviceSelector.persistentKey = device.persistentKey;
                }
                if(!deviceSelector.persistentKey.has_value())
                {
                    if(!deviceScopeRequested)
                    {
                        deviceSelector.origin = device.origin;
                        deviceSelector.vendorId = device.vendorId;
                        deviceSelector.productId = device.productId;
                        deviceSelector.categories = device.categories;
                    }
                    status = Types::Binding::Status::WeakIdentity;
                }
                deviceSelector.singleDevice = true;
            }
            else if(
                deviceScopeRequested && deviceSelector.persistentKey.has_value() &&
                device.identityConfidence < Input::Types::IdentityConfidence::ConnectionPath)
            {
                status = Types::Binding::Status::WeakIdentity;
            }

            if(deviceLocalIdentity && device.identityConfidence < Input::Types::IdentityConfidence::ConnectionPath)
            {
                status = Types::Binding::Status::WeakIdentity;
            }

            Types::Binding::ElementSelector elementSelector{};
            if(standardIsPortable)
            {
                elementSelector.standard = element.identity.standard;
                if(element.kind != Input::Types::ValueKind::Boolean)
                {
                    elementSelector.reporting = element.reporting;
                }
            }
            else
            {
                if(!element.persistentKey.empty() && !element.identity.isValid())
                {
                    elementSelector.persistentKey = element.persistentKey;
                }
                elementSelector.standard = element.identity.standard;
                elementSelector.hid = element.identity.hid;
                if(element.controlKind != Input::Types::ControlKind::Unknown)
                {
                    elementSelector.controlKind = element.controlKind;
                }
                elementSelector.valueKind = element.kind;
                elementSelector.reporting = element.reporting;
            }
            elementSelector.singleControl = true;

            if(element.persistentKey.empty() && !element.identity.isValid())
            {
                status = Types::Binding::Status::WeakIdentity;
            }

            return Types::Binding::ControlSelector::matching(std::move(deviceSelector), std::move(elementSelector));
        }

        [[nodiscard]] Types::Binding::Status assessSelector(
            const Types::Binding::ControlSelector &selector,
            const Input::Types::DeviceInfo &device,
            std::span<const Input::Types::DeviceInfo> devices)
        {
            std::size_t deviceMatches = 0;
            for(const Input::Types::DeviceInfo &candidate : devices)
            {
                deviceMatches +=
                    static_cast<std::size_t>(candidate.connected && Input::Query::matches(candidate, Helpers::inputSelector(selector.device)));
            }
            if(selector.device.singleDevice && deviceMatches > 1)
            {
                return Types::Binding::Status::Ambiguous;
            }

            std::size_t elementMatches = 0;
            for(auto candidate = device.elements.begin(); candidate != device.elements.end(); ++candidate)
            {
                if(!Helpers::matches(device, *candidate, selector))
                {
                    continue;
                }

                const bool duplicate = std::any_of(
                    device.elements.begin(),
                    candidate,
                    [&device, &selector, &candidate](const Input::Types::ElementInfo &prior)
                    {
                        return Helpers::matches(device, prior, selector) && prior.reporting == candidate->reporting &&
                               Helpers::sameIdentity(prior.identity, candidate->identity);
                    });
                elementMatches += static_cast<std::size_t>(!duplicate);
            }
            return selector.element.singleControl && elementMatches > 1 ? Types::Binding::Status::Ambiguous : Types::Binding::Status::Ready;
        }

        // ------------------------------------------------------------
        // Discrete control transitions
        // ------------------------------------------------------------

        [[nodiscard]] const Input::Types::ControlEvent *controlTransition(const Input::Types::Event &event) noexcept
        {
            if(event.kind != Input::Types::EventKind::ControlChanged)
            {
                return nullptr;
            }
            return std::get_if<Input::Types::ControlEvent>(&event.data);
        }

        [[nodiscard]] bool transitionForDiscreteControl(
            const Input::Types::Event &event,
            const Input::Types::ElementInfo &element,
            const CapturedControl *tracked,
            bool &active,
            Input::Types::Value &releaseValue)
        {
            if(const Input::Types::ControlEvent *control = controlTransition(event); control != nullptr)
            {
                active = control->active;
                return true;
            }

            const std::optional<ValueObservation> observation = valueObservation(event, element.reporting);
            if(!observation.has_value() || observation->value == nullptr)
            {
                return false;
            }

            const bool *currentBoolean = std::get_if<bool>(observation->value);
            const bool *previousBoolean = observation->previousValue == nullptr ? nullptr : std::get_if<bool>(observation->previousValue);
            if(currentBoolean != nullptr)
            {
                if(!observation->previousKnown)
                {
                    active = *currentBoolean;
                    return active;
                }
                if(previousBoolean == nullptr || *currentBoolean == *previousBoolean)
                {
                    return false;
                }
                active = *currentBoolean;
                return true;
            }

            if(!observation->previousKnown || observation->previousValue == nullptr)
            {
                return false;
            }

            if(!isSwitch(element) || *observation->value == *observation->previousValue)
            {
                return false;
            }

            if(tracked != nullptr)
            {
                releaseValue = tracked->releaseValue;
                active = *observation->value != releaseValue;
                return true;
            }

            releaseValue = *observation->previousValue;
            active = !isNeutralSwitchValue(element, *observation->value);
            return true;
        }

        // ------------------------------------------------------------
        // Captured control and axis state
        // ------------------------------------------------------------

        [[nodiscard]] CapturedControl *findCapturedControl(Internal::BindingCaptureState &state, Types::Binding::ControlRef ref) noexcept
        {
            const auto found = std::find_if(
                state.controls.begin(),
                state.controls.end(),
                [ref](const CapturedControl &control)
                {
                    return control.ref == ref;
                });
            return found == state.controls.end() ? nullptr : &*found;
        }

        [[nodiscard]] CapturedAxis *findAxisCandidate(
            Internal::BindingCaptureState &state,
            Types::Binding::ControlRef ref,
            std::uint8_t component) noexcept
        {
            const auto found = std::find_if(
                state.axes.begin(),
                state.axes.end(),
                [ref, component](const CapturedAxis &candidate)
                {
                    return candidate.ref == ref && candidate.component == component;
                });
            return found == state.axes.end() ? nullptr : &*found;
        }

        [[nodiscard]] bool processDiscreteEvent(
            Internal::BindingCaptureState &state,
            const Input::Types::Event &event,
            const Input::Types::DeviceInfo &device,
            const Input::Types::ElementInfo &element,
            std::span<const Input::Types::DeviceInfo> devices)
        {
            const Types::Binding::ControlRef ref{.device = device.id, .element = element.id, .identity = element.identity};
            CapturedControl *tracked = findCapturedControl(state, ref);
            bool active = false;
            Input::Types::Value releaseValue{};
            if(!transitionForDiscreteControl(event, element, tracked, active, releaseValue))
            {
                return false;
            }

            if(tracked != nullptr)
            {
                tracked->active = active;
                return true;
            }
            if(!active || state.mode == CaptureMode::AbsoluteValue || state.mode == CaptureMode::RelativeValue)
            {
                return false;
            }

            if(state.mode == CaptureMode::Undetermined)
            {
                state.mode = CaptureMode::Chord;
            }
            if(state.mode != CaptureMode::Chord)
            {
                return false;
            }

            Types::Binding::Status bindingStatus = Types::Binding::Status::Ready;
            Types::Binding::ControlSelector selector = makeSelector(state.options, device, element, bindingStatus);
            bindingStatus = mergeStatus(bindingStatus, assessSelector(selector, device, devices));

            Types::Binding::CapturedChord &chord = std::get<Types::Binding::CapturedChord>(state.result.source);
            const auto existingSelector = std::find(chord.controls.begin(), chord.controls.end(), selector);
            if(existingSelector == chord.controls.end())
            {
                if(chord.controls.size() >= state.options.maximumChordControls)
                {
                    state.state = Types::Binding::CaptureState::LimitReached;
                    state.hasResult = false;
                    return true;
                }

                chord.controls.push_back(std::move(selector));
            }
            state.controls.push_back({
                .ref = ref,
                .releaseValue = releaseValue,
                .active = true,
            });
            state.result.status = mergeStatus(state.result.status, bindingStatus);
            state.state = Types::Binding::CaptureState::Collecting;
            return true;
        }

        // ------------------------------------------------------------
        // Numeric control movement
        // ------------------------------------------------------------

        void processAxisEvent(
            Internal::BindingCaptureState &state,
            const Input::Types::Event &event,
            const Input::Types::DeviceInfo &device,
            const Input::Types::ElementInfo &element,
            std::span<const Input::Types::DeviceInfo> devices)
        {
            const std::optional<ValueObservation> observation = valueObservation(event, element.reporting);
            if(!observation.has_value() || observation->value == nullptr)
            {
                return;
            }
            if(observation->reporting == Input::Types::ReportingMode::Absolute &&
               (!observation->previousKnown || observation->previousValue == nullptr))
            {
                return;
            }

            const CaptureMode requestedMode =
                observation->reporting == Input::Types::ReportingMode::Relative ? CaptureMode::RelativeValue : CaptureMode::AbsoluteValue;
            if(state.mode != CaptureMode::Undetermined && state.mode != requestedMode)
            {
                return;
            }

            const Types::Binding::ControlRef ref{.device = device.id, .element = element.id, .identity = element.identity};
            bool observedMovement = false;
            for(std::uint8_t component = 0; component < 16; ++component)
            {
                const std::optional<double> current = componentValue(*observation->value, component);
                if(!current.has_value())
                {
                    break;
                }

                if(requestedMode == CaptureMode::RelativeValue)
                {
                    const double delta = std::abs(*current);
                    if(delta == 0.0)
                    {
                        continue;
                    }

                    CapturedAxis *candidate = findAxisCandidate(state, ref, component);
                    if(candidate == nullptr)
                    {
                        Types::Binding::Status bindingStatus = Types::Binding::Status::Ready;
                        Types::Binding::ControlSelector selector = makeSelector(state.options, device, element, bindingStatus);
                        bindingStatus = mergeStatus(bindingStatus, assessSelector(selector, device, devices));
                        state.axes.push_back({
                            .ref = ref,
                            .selector = std::move(selector),
                            .status = bindingStatus,
                            .reporting = observation->reporting,
                            .component = component,
                        });
                        candidate = &state.axes.back();
                    }

                    candidate->movement += delta;
                    observedMovement = true;
                    continue;
                }

                const std::optional<double> previous = componentValue(*observation->previousValue, component);
                if(!previous.has_value())
                {
                    continue;
                }

                CapturedAxis *candidate = findAxisCandidate(state, ref, component);
                AxisScale scale{};
                if(candidate != nullptr)
                {
                    scale = {.center = candidate->center, .scale = candidate->scale, .calibrated = candidate->calibrated};
                }
                else
                {
                    const Input::Types::ComponentInfo *metadata = componentInfo(element, component);
                    scale = axisScale(metadata == nullptr ? nullptr : &metadata->numeric, *previous);
                }

                const double movement = movementMagnitude(*current, scale);
                const double activationThreshold = scale.calibrated ? static_cast<double>(state.options.axisActivationThreshold) : 1.0e-9;
                if(candidate == nullptr && movement <= activationThreshold)
                {
                    continue;
                }

                if(candidate == nullptr)
                {
                    Types::Binding::Status bindingStatus = Types::Binding::Status::Ready;
                    Types::Binding::ControlSelector selector = makeSelector(state.options, device, element, bindingStatus);
                    bindingStatus = mergeStatus(bindingStatus, assessSelector(selector, device, devices));
                    state.axes.push_back({
                        .ref = ref,
                        .selector = std::move(selector),
                        .status = bindingStatus,
                        .reporting = observation->reporting,
                        .component = component,
                        .center = scale.center,
                        .scale = scale.scale,
                        .movement = movement,
                        .calibrated = scale.calibrated,
                    });
                    observedMovement = true;
                    continue;
                }

                candidate->movement = std::max(candidate->movement, movement);
                observedMovement = observedMovement || *current != *previous;
            }

            if(observedMovement)
            {
                state.mode = requestedMode;
                state.state = Types::Binding::CaptureState::Collecting;
            }
        }

        // ------------------------------------------------------------
        // Capture completion
        // ------------------------------------------------------------

        void releaseCandidateStorage(Internal::BindingCaptureState &state) noexcept
        {
            std::vector<Internal::CapturedControlRuntime>{}.swap(state.controls);
            std::vector<Internal::CapturedAxisRuntime>{}.swap(state.axes);
        }

        void completeChord(Internal::BindingCaptureState &state) noexcept
        {
            releaseCandidateStorage(state);
            state.state = Types::Binding::CaptureState::Captured;
            state.hasResult = true;
        }

        void completeAxis(Internal::BindingCaptureState &state) noexcept
        {
            if(state.axes.empty())
            {
                return;
            }

            const auto selected = std::max_element(
                state.axes.begin(),
                state.axes.end(),
                [](const CapturedAxis &left, const CapturedAxis &right)
                {
                    return left.movement < right.movement;
                });
            state.result.source = Types::Binding::CapturedValue{
                .control = std::move(selected->selector),
                .component = selected->component,
                .reporting = selected->reporting,
            };
            state.result.status = selected->status;
            releaseCandidateStorage(state);
            state.state = Types::Binding::CaptureState::Captured;
            state.hasResult = true;
        }

        [[nodiscard]] bool selectorMatchesCaptured(
            const Types::Binding::ControlSelector &expected,
            const Types::Binding::ControlSelector &captured) noexcept
        {
            const Types::Binding::DeviceSelector &expectedDevice = expected.device;
            const Types::Binding::DeviceSelector &capturedDevice = captured.device;
            if((expectedDevice.persistentKey.has_value() && expectedDevice.persistentKey != capturedDevice.persistentKey) ||
               (expectedDevice.origin.has_value() && expectedDevice.origin != capturedDevice.origin) ||
               (expectedDevice.vendorId.has_value() && expectedDevice.vendorId != capturedDevice.vendorId) ||
               (expectedDevice.productId.has_value() && expectedDevice.productId != capturedDevice.productId) ||
               ((capturedDevice.categories & expectedDevice.categories) != expectedDevice.categories))
            {
                return false;
            }

            const Types::Binding::ElementSelector &expectedElement = expected.element;
            const Types::Binding::ElementSelector &capturedElement = captured.element;
            return (!expectedElement.persistentKey.has_value() || expectedElement.persistentKey == capturedElement.persistentKey) &&
                   (!expectedElement.standard.has_value() || expectedElement.standard == capturedElement.standard) &&
                   (!expectedElement.hid.has_value() || expectedElement.hid == capturedElement.hid) &&
                   (!expectedElement.controlKind.has_value() || expectedElement.controlKind == capturedElement.controlKind) &&
                   (!expectedElement.valueKind.has_value() || expectedElement.valueKind == capturedElement.valueKind) &&
                   (!expectedElement.reporting.has_value() || expectedElement.reporting == capturedElement.reporting);
        }

        [[nodiscard]] bool assignDistinctControl(
            std::size_t expectedIndex,
            std::span<const Types::Binding::ControlSelector> expected,
            std::span<const Types::Binding::ControlSelector> captured,
            std::array<std::size_t, kMaximumChordControls> &selectorByControl,
            std::uint32_t &visitedControls) noexcept
        {
            for(std::size_t capturedIndex = 0; capturedIndex < captured.size(); ++capturedIndex)
            {
                const std::uint32_t controlBit = std::uint32_t{1} << capturedIndex;
                if((visitedControls & controlBit) != 0 || !selectorMatchesCaptured(expected[expectedIndex], captured[capturedIndex]))
                {
                    continue;
                }

                visitedControls |= controlBit;
                const std::size_t assignedSelector = selectorByControl[capturedIndex];
                if(assignedSelector == kUnassignedSelector ||
                   assignDistinctControl(assignedSelector, expected, captured, selectorByControl, visitedControls))
                {
                    selectorByControl[capturedIndex] = expectedIndex;
                    return true;
                }
            }

            return false;
        }
    } // namespace

    // ------------------------------------------------------------
    // Capture lifecycle and frame processing
    // ------------------------------------------------------------

    BindingCapture::BindingCapture() noexcept = default;

    BindingCapture::BindingCapture(std::unique_ptr<Internal::BindingCaptureState> state) noexcept
        : state_(std::move(state))
    {
    }

    BindingCapture::BindingCapture(BindingCapture &&) noexcept = default;
    BindingCapture &BindingCapture::operator=(BindingCapture &&) noexcept = default;
    BindingCapture::~BindingCapture() = default;

    Result<BindingCapture> BindingCapture::create(const Input::Types::Frame &baseline, Types::Binding::CaptureOptions options)
    {
        if(!options.isValid())
        {
            return Result<BindingCapture>::failure(failure(Code::InvalidArgument));
        }

        try
        {
            auto state = std::make_unique<Internal::BindingCaptureState>();
            state->options = std::move(options);
            if(state->options.mode == Types::Binding::CaptureMode::Chord)
            {
                state->mode = Internal::BindingCaptureMode::Chord;
            }
            state->controls.reserve(state->options.maximumChordControls);
            state->axes.reserve(8);
            std::get<Types::Binding::CapturedChord>(state->result.source).controls.reserve(state->options.maximumChordControls);
            state->lastFrameSequence = baseline.sequence();
            for(const Input::Types::Event &event : baseline.events())
            {
                state->lastEventSequence = std::max(state->lastEventSequence, event.sequence);
            }
            return Result<BindingCapture>::success(BindingCapture{std::move(state)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<BindingCapture>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<BindingCapture> BindingCapture::create(const Input::Types::Frame &baseline, Types::UpdateScope, Types::Binding::CaptureOptions options)
    {
        return create(baseline, std::move(options));
    }

    Result<Types::Binding::CaptureState> BindingCapture::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed)
    {
        return updateImpl(frame, devices, elapsed, std::nullopt);
    }

    Result<Types::Binding::CaptureState> BindingCapture::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed,
        Types::UpdateScope scope)
    {
        return updateImpl(frame, devices, elapsed, scope);
    }

    Result<Types::Binding::CaptureState> BindingCapture::updateImpl(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed,
        std::optional<Types::UpdateScope> scope)
    {
        if(state_ == nullptr)
        {
            return Result<Types::Binding::CaptureState>::failure(failure(Code::NotOpen));
        }
        if(!std::isfinite(elapsed.count()) || elapsed.count() < 0.0F)
        {
            return Result<Types::Binding::CaptureState>::failure(failure(Code::InvalidArgument));
        }
        if(state_->state == Types::Binding::CaptureState::Captured || state_->state == Types::Binding::CaptureState::LimitReached ||
           state_->state == Types::Binding::CaptureState::Interrupted || state_->state == Types::Binding::CaptureState::Cancelled ||
           state_->state == Types::Binding::CaptureState::TimedOut)
        {
            return Result<Types::Binding::CaptureState>::success(state_->state);
        }
        if(frame.sequence() <= state_->lastFrameSequence)
        {
            return Result<Types::Binding::CaptureState>::success(state_->state);
        }
        state_->lastFrameSequence = frame.sequence();
        state_->elapsed += elapsed.count();
        if(frame.discontinuity())
        {
            // Discard the uncertain candidate and wait for a complete Input interval.
            state_->controls.clear();
            state_->axes.clear();
            state_->mode = state_->options.mode == Types::Binding::CaptureMode::Chord ? CaptureMode::Chord : CaptureMode::Undetermined;
            state_->axisSelectionElapsed = 0.0F;
            state_->hasResult = false;
            state_->result.source = Types::Binding::CapturedChord{};
            state_->result.status = Types::Binding::Status::Ready;
            for(const Input::Types::Event &event : frame.events())
            {
                state_->lastEventSequence = std::max(state_->lastEventSequence, event.sequence);
            }
            state_->state = state_->elapsed >= state_->options.timeout.count() ? Types::Binding::CaptureState::TimedOut
                                                                               : Types::Binding::CaptureState::Resynchronizing;
            if(state_->state == Types::Binding::CaptureState::TimedOut)
            {
                releaseCandidateStorage(*state_);
            }
            return Result<Types::Binding::CaptureState>::success(state_->state);
        }

        if(state_->state == Types::Binding::CaptureState::Resynchronizing)
        {
            state_->state = Types::Binding::CaptureState::Waiting;
        }

        try
        {
            // Collect the first input class observed after capture starts.
            for(const Input::Types::Event &event : frame.events())
            {
                if(event.sequence <= state_->lastEventSequence)
                {
                    continue;
                }
                state_->lastEventSequence = event.sequence;
                if(scope.has_value() && (event.surface.isValid() ? event.surface != scope->surface : !scope->includeDeviceWide))
                {
                    continue;
                }
                if(event.cause == Input::Types::EventCause::Resynchronized ||
                   (event.kind != Input::Types::EventKind::ControlChanged && event.kind != Input::Types::EventKind::ElementChanged &&
                    event.kind != Input::Types::EventKind::ControlValueChanged))
                {
                    continue;
                }

                Input::Types::DeviceId eventDevice{};
                const Input::Types::ElementInfo *element = Helpers::findEventElement(event, devices, eventDevice);
                if(element == nullptr)
                {
                    continue;
                }
                const Input::Types::DeviceInfo *device = Input::Query::findDevice(devices, eventDevice);
                if(device == nullptr || !matchesCaptureFilter(state_->options, *device, *element))
                {
                    continue;
                }

                const bool captureChord = state_->options.mode != Types::Binding::CaptureMode::Numeric &&
                                          (state_->mode == CaptureMode::Undetermined || state_->mode == CaptureMode::Chord);
                const bool captureNumeric = state_->options.mode != Types::Binding::CaptureMode::Chord &&
                                            (state_->mode == CaptureMode::Undetermined || state_->mode == CaptureMode::AbsoluteValue ||
                                             state_->mode == CaptureMode::RelativeValue);

                if(captureChord)
                {
                    static_cast<void>(processDiscreteEvent(*state_, event, *device, *element, devices));
                }
                if(state_->state == Types::Binding::CaptureState::LimitReached)
                {
                    releaseCandidateStorage(*state_);
                    break;
                }
                if(state_->mode == CaptureMode::Chord && !state_->controls.empty() &&
                   std::none_of(
                       state_->controls.begin(),
                       state_->controls.end(),
                       [](const CapturedControl &control)
                       {
                           return control.active;
                       }))
                {
                    completeChord(*state_);
                    break;
                }
                if(captureNumeric)
                {
                    processAxisEvent(*state_, event, *device, *element, devices);
                }
            }

            // Select the strongest candidate from a fixed window; movement need not stop.
            if((state_->mode == CaptureMode::AbsoluteValue || state_->mode == CaptureMode::RelativeValue) && !state_->axes.empty())
            {
                state_->axisSelectionElapsed += elapsed.count();
                const bool reachedKnownLimit = std::any_of(
                    state_->axes.begin(),
                    state_->axes.end(),
                    [](const CapturedAxis &candidate)
                    {
                        return candidate.reporting == Input::Types::ReportingMode::Absolute && candidate.calibrated && candidate.movement >= 1.0;
                    });
                if(reachedKnownLimit || state_->axisSelectionElapsed >= state_->options.axisSelectionWindow.count())
                {
                    completeAxis(*state_);
                }
            }

            // A timeout rejects incomplete captures rather than saving held inputs.
            if(state_->state != Types::Binding::CaptureState::Captured && state_->elapsed >= state_->options.timeout.count())
            {
                state_->state = Types::Binding::CaptureState::TimedOut;
                state_->hasResult = false;
                releaseCandidateStorage(*state_);
            }

            return Result<Types::Binding::CaptureState>::success(state_->state);
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::Binding::CaptureState>::failure(failure(Code::OutOfMemory));
        }
    }

    void BindingCapture::cancel() noexcept
    {
        if(state_ != nullptr && state_->state != Types::Binding::CaptureState::Captured &&
           state_->state != Types::Binding::CaptureState::LimitReached && state_->state != Types::Binding::CaptureState::Interrupted &&
           state_->state != Types::Binding::CaptureState::TimedOut)
        {
            state_->state = Types::Binding::CaptureState::Cancelled;
            state_->hasResult = false;
            releaseCandidateStorage(*state_);
        }
    }

    const Types::Binding::Captured *BindingCapture::result() const noexcept
    {
        return state_ != nullptr && state_->hasResult ? &state_->result : nullptr;
    }

    Types::Binding::CaptureState BindingCapture::state() const noexcept
    {
        return state_ == nullptr ? Types::Binding::CaptureState::Cancelled : state_->state;
    }

    bool BindingCapture::isChordComplete(std::span<const Types::Binding::ControlSelector> expected) const noexcept
    {
        if(state_ == nullptr || expected.empty() ||
           (state_->state != Types::Binding::CaptureState::Collecting && state_->state != Types::Binding::CaptureState::Captured))
        {
            return false;
        }

        const auto *captured = std::get_if<Types::Binding::CapturedChord>(&state_->result.source);
        if(captured == nullptr || captured->controls.size() < expected.size() || captured->controls.size() > kMaximumChordControls ||
           expected.size() > kMaximumChordControls)
        {
            return false;
        }

        std::array<std::size_t, kMaximumChordControls> selectorByControl{};
        selectorByControl.fill(kUnassignedSelector);

        for(std::size_t expectedIndex = 0; expectedIndex < expected.size(); ++expectedIndex)
        {
            if(!expected[expectedIndex].isValid())
            {
                return false;
            }

            std::uint32_t visitedControls = 0;
            if(!assignDistinctControl(expectedIndex, expected, captured->controls, selectorByControl, visitedControls))
            {
                return false;
            }
        }

        return true;
    }
} // namespace GameWIP::Action
