/// @file binding_capture.cpp
/// @brief Captures persistent selectors from logical Input events.

#include "action/action.h"

#include "action/internal/action_state.h"
#include "action/internal/helpers/action_helpers.h"
#include "input/query.h"
#include "status/result.h"

#include <algorithm>
#include <cmath>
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

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }

        [[nodiscard]] bool hasRelativeNumericValue(const Input::Types::Value &value) noexcept
        {
            for(std::uint8_t component = 0; component < 16; ++component)
            {
                const std::optional<double> sample = Helpers::numericComponent(value, component);
                if(sample.has_value() && std::isfinite(*sample) && *sample != 0.0)
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool activatingValue(
            const Input::Types::Value &value,
            const Input::Types::Value &previousValue,
            bool previousKnown,
            Input::Types::ReportingMode reporting) noexcept
        {
            if(const bool *current = std::get_if<bool>(&value); current != nullptr)
            {
                if(!*current)
                {
                    return false;
                }
                if(reporting == Input::Types::ReportingMode::Relative)
                {
                    return true;
                }

                const bool *previous = std::get_if<bool>(&previousValue);
                return previousKnown && previous != nullptr && !*previous;
            }

            if(reporting == Input::Types::ReportingMode::Relative)
            {
                return hasRelativeNumericValue(value);
            }
            return previousKnown && value != previousValue;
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
            const Input::Types::DeviceInfo &device,
            const Input::Types::ElementInfo &element,
            Types::Binding::Status &status)
        {
            Types::Binding::DeviceSelector deviceSelector{};
            if(!device.persistentKey.empty())
            {
                deviceSelector.persistentKey = device.persistentKey;
            }
            else
            {
                deviceSelector.origin = device.origin;
                deviceSelector.vendorId = device.vendorId;
                deviceSelector.productId = device.productId;
                deviceSelector.categories = device.categories;
                status = Types::Binding::Status::WeakIdentity;
            }
            deviceSelector.singleDevice = true;

            if(device.identityConfidence < Input::Types::IdentityConfidence::ConnectionPath)
            {
                status = Types::Binding::Status::WeakIdentity;
            }

            Types::Binding::ElementSelector elementSelector{};
            if(!element.persistentKey.empty())
            {
                elementSelector.persistentKey = element.persistentKey;
            }
            if(element.persistentKey.empty())
            {
                elementSelector.standard = element.identity.standard;
                elementSelector.hid = element.identity.hid;
            }
            if(element.controlKind != Input::Types::ControlKind::Unknown)
            {
                elementSelector.controlKind = element.controlKind;
            }
            elementSelector.valueKind = element.kind;
            elementSelector.reporting = element.reporting;
            elementSelector.singleControl = true;

            if(element.persistentKey.empty() && !element.identity.isValid())
            {
                status = Types::Binding::Status::WeakIdentity;
            }

            return Types::Binding::ControlSelector::matching(std::move(deviceSelector), std::move(elementSelector));
        }

        [[nodiscard]] bool activatingEvent(
            const Input::Types::Event &event,
            const Input::Types::DeviceInfo &device,
            const Input::Types::ElementInfo &element)
        {
            if(event.cause == Input::Types::EventCause::Resynchronized)
            {
                return false;
            }

            if(const auto *control = std::get_if<Input::Types::ControlEvent>(&event.data); control != nullptr)
            {
                return event.kind == Input::Types::EventKind::ControlChanged && control->device == device.id && control->active &&
                       !control->previousActive && Helpers::sameIdentity(element.identity, control->identity);
            }
            if(const auto *value = std::get_if<Input::Types::ControlValueEvent>(&event.data); value != nullptr)
            {
                if(event.kind != Input::Types::EventKind::ControlValueChanged || value->device != device.id ||
                   Helpers::sameIdentity(element.identity, value->identity) == false || value->validity != Input::Types::ValueValidity::Valid)
                {
                    return false;
                }
                return activatingValue(value->value, value->previousValue, value->previousKnown, value->reporting);
            }
            if(const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data); elementEvent != nullptr)
            {
                if(event.kind != Input::Types::EventKind::ElementChanged || elementEvent->id != element.id)
                {
                    return false;
                }

                return activatingValue(elementEvent->value, elementEvent->previousValue, elementEvent->previousKnown, element.reporting);
            }
            return false;
        }

        [[nodiscard]] Types::Binding::Status assessSelector(
            const Types::Binding::ControlSelector &selector,
            const Input::Types::DeviceInfo &device,
            const Input::Types::ElementInfo &element,
            std::span<const Input::Types::DeviceInfo> devices)
        {
            if(device.identityConfidence < Input::Types::IdentityConfidence::ConnectionPath || device.persistentKey.empty() ||
               (element.persistentKey.empty() && !element.identity.isValid()))
            {
                return Types::Binding::Status::WeakIdentity;
            }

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
            for(const Input::Types::ElementInfo &candidate : device.elements)
            {
                elementMatches += static_cast<std::size_t>(Helpers::matches(device, candidate, selector));
            }
            if(selector.element.singleControl && elementMatches > 1)
            {
                return Types::Binding::Status::Ambiguous;
            }
            return Types::Binding::Status::Ready;
        }
    } // namespace

    BindingCapture::BindingCapture(std::unique_ptr<Internal::BindingCaptureState> state) noexcept
        : state_(std::move(state))
    {
    }

    BindingCapture::BindingCapture(BindingCapture &&) noexcept = default;
    BindingCapture &BindingCapture::operator=(BindingCapture &&) noexcept = default;
    BindingCapture::~BindingCapture() = default;

    Result<BindingCapture> BindingCapture::create(Types::Binding::CaptureOptions options)
    {
        if(!options.isValid())
        {
            return Result<BindingCapture>::failure(failure(Code::InvalidArgument));
        }

        try
        {
            auto state = std::make_unique<Internal::BindingCaptureState>();
            state->options = std::move(options);
            state->result.controls.reserve(state->options.maximumChordControls);
            state->controls.reserve(state->options.maximumChordControls);
            return Result<BindingCapture>::success(BindingCapture{std::move(state)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<BindingCapture>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<Types::Binding::CaptureState> BindingCapture::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed)
    {
        if(state_ == nullptr)
        {
            return Result<Types::Binding::CaptureState>::failure(failure(Code::NotOpen));
        }
        if(!std::isfinite(elapsed.count()) || elapsed.count() < 0.0F)
        {
            return Result<Types::Binding::CaptureState>::failure(failure(Code::InvalidArgument));
        }
        if(state_->state == Types::Binding::CaptureState::Captured || state_->state == Types::Binding::CaptureState::Cancelled ||
           state_->state == Types::Binding::CaptureState::TimedOut)
        {
            return Result<Types::Binding::CaptureState>::success(state_->state);
        }

        try
        {
            state_->elapsed += elapsed.count();
            if(state_->state == Types::Binding::CaptureState::Collecting)
            {
                state_->chordElapsed += elapsed.count();
            }

            // Collect logical presses while the chord window remains open.
            for(const Input::Types::Event &event : frame.events())
            {
                if(event.kind != Input::Types::EventKind::ControlChanged && event.kind != Input::Types::EventKind::ElementChanged &&
                   event.kind != Input::Types::EventKind::ControlValueChanged)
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
                if(device == nullptr || !device->connected || !Input::Query::matches(*device, Helpers::inputSelector(state_->options.device)) ||
                   (state_->options.controlKind.has_value() && element->controlKind != *state_->options.controlKind) ||
                   !activatingEvent(event, *device, *element))
                {
                    continue;
                }

                const Types::Binding::ControlRef controlRef{.device = device->id, .element = element->id, .identity = element->identity};
                const bool duplicate = std::find(state_->controls.begin(), state_->controls.end(), controlRef) != state_->controls.end();
                if(duplicate)
                {
                    continue;
                }

                Types::Binding::Status bindingStatus = Types::Binding::Status::Ready;
                Types::Binding::ControlSelector selector = makeSelector(*device, *element, bindingStatus);
                bindingStatus = mergeStatus(bindingStatus, assessSelector(selector, *device, *element, devices));
                state_->controls.push_back(controlRef);
                state_->result.controls.push_back(std::move(selector));
                state_->result.status = mergeStatus(state_->result.status, bindingStatus);

                if(state_->state == Types::Binding::CaptureState::Waiting)
                {
                    state_->state = Types::Binding::CaptureState::Collecting;
                    state_->chordElapsed = 0.0F;
                }
                if(!state_->options.captureChord || state_->result.controls.size() >= state_->options.maximumChordControls)
                {
                    state_->state = Types::Binding::CaptureState::Captured;
                    state_->hasResult = true;
                    break;
                }
            }

            if(state_->state == Types::Binding::CaptureState::Collecting && state_->chordElapsed >= state_->options.chordWindow.count())
            {
                state_->state = Types::Binding::CaptureState::Captured;
                state_->hasResult = !state_->result.controls.empty();
            }
            if(state_->state != Types::Binding::CaptureState::Captured && state_->elapsed >= state_->options.timeout.count())
            {
                state_->state = state_->result.controls.empty() ? Types::Binding::CaptureState::TimedOut : Types::Binding::CaptureState::Captured;
                state_->hasResult = state_->state == Types::Binding::CaptureState::Captured;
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
        if(state_ != nullptr && state_->state != Types::Binding::CaptureState::Captured)
        {
            state_->state = Types::Binding::CaptureState::Cancelled;
            state_->hasResult = false;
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
} // namespace GameWIP::Action
