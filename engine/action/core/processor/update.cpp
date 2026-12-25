/// @file update.cpp
/// @brief Applies one Input frame to the Action processor.
#include "action/action.h"

#include "action/internal/action_state.h"
#include "action/internal/processor_helpers.h"
#include "status/result.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <span>
#include <vector>

namespace GameWIP::Action
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Result;
        using GameWIP::Status::Types::Status;

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }
    } // namespace

    Result<void> Processor::update(const Input::Types::Frame &frame, std::span<const Input::Types::DeviceInfo> devices, Types::Seconds elapsed)
    {
        return updateImpl(frame, devices, elapsed, std::nullopt);
    }

    Result<void> Processor::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed,
        Types::UpdateScope scope)
    {
        return updateImpl(frame, devices, elapsed, scope);
    }

    Result<void> Processor::updateImpl(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Types::Seconds elapsed,
        std::optional<Types::UpdateScope> scope)
    {
        // Validate the request and prevent recursive frame updates.
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::NotOpen));
        }
        if(state_->updating)
        {
            return Result<void>::failure(failure(Code::ResourceBusy));
        }
        if(!std::isfinite(elapsed.count()) || elapsed.count() < 0.0F)
        {
            return Result<void>::failure(failure(Code::InvalidArgument));
        }
        const bool scopeChanged = state_->latestScope != scope;
        const bool discontinuity = frame.discontinuity() || scopeChanged;

        // Prepare the latest state snapshot before mutating processor state. Device descriptors
        // only need copying when Input publishes a new descriptor revision.
        const bool deviceSnapshotChanged = !state_->hasLatestInputSnapshot || frame.deviceRevision() != state_->latestDeviceRevision;
        const auto acceptsSurface = [scope](Input::Types::SurfaceId surface)
        {
            if(!scope.has_value())
            {
                return true;
            }
            return surface.isValid() ? surface == scope->surface : scope->includeDeviceWide;
        };
        try
        {
            if(deviceSnapshotChanged)
            {
                state_->pendingLatestDevices.assign(devices.begin(), devices.end());
            }
            state_->pendingLatestElementStates.clear();
            state_->pendingLatestControlStates.clear();
            for(const Input::Types::ElementState &element : frame.states())
            {
                if(acceptsSurface(element.surface))
                {
                    state_->pendingLatestElementStates.push_back(element);
                }
            }
            for(const Input::Types::ControlState &control : frame.controlStates())
            {
                if(acceptsSurface(control.surface))
                {
                    state_->pendingLatestControlStates.push_back(control);
                }
            }
        }
        catch(const std::bad_alloc &)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }

        struct UpdateGuard
        {
            bool &updating;
            explicit UpdateGuard(bool &value) noexcept
                : updating(value)
            {
                updating = true;
            }
            ~UpdateGuard()
            {
                updating = false;
            }
        } guard{state_->updating};

        // Clear transition flags from the preceding frame.
        for(Types::ActionState &action : state_->actions)
        {
            action.activated = false;
            action.deactivated = false;
        }

        // Resolve descriptors only when Input publishes a new descriptor revision.
        const bool descriptorStateChanged = !state_->descriptorsResolved || frame.deviceRevision() != state_->deviceRevision;
        const bool connectionStateChanged = std::any_of(
            frame.events().begin(),
            frame.events().end(),
            [acceptsSurface](const Input::Types::Event &event)
            {
                return acceptsSurface(event.surface) &&
                       (event.kind == Input::Types::EventKind::DeviceConnected || event.kind == Input::Types::EventKind::DeviceChanged);
            });
        try
        {
            Internal::resolveBindings(*state_, devices, frame.deviceRevision());
        }
        catch(const std::bad_alloc &)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }

        // Reset relative samples and invalidate state across dropped-event intervals.
        for(Internal::BindingRuntime &binding : state_->bindings)
        {
            for(Internal::ResolvedControl &control : binding.controls)
            {
                if(control.reporting == Input::Types::ReportingMode::Relative && control.valueKind != Input::Types::ValueKind::Boolean)
                {
                    control.valueKnown = false;
                    control.value = std::monostate{};
                }
                if(discontinuity)
                {
                    control.active = false;
                    control.thresholdActive = false;
                    control.armed = false;
                    control.valueKnown = false;
                    control.value = std::monostate{};
                }
            }
            if(discontinuity)
            {
                for(Internal::BindingDeviceRuntime &device : binding.devices)
                {
                    device.active = false;
                    device.rawActive = false;
                    device.holdTriggered = false;
                    device.repeatDelayDone = false;
                    device.pressSeconds = 0.0F;
                    device.gestureSeconds = 0.0F;
                    device.repeatSeconds = 0.0F;
                    device.tapGapSeconds = 0.0F;
                    device.tapCount = 0;
                }
                binding.chord = {};
                std::fill(binding.chordSelectorSequences.begin(), binding.chordSelectorSequences.end(), 0);
            }
        }
        Internal::refreshAllActions(*state_);

        // Advance timers, then apply events in their captured order.
        Internal::advanceGestures(*state_, elapsed.count());
        for(const Input::Types::Event &event : frame.events())
        {
            if(!acceptsSurface(event.surface))
            {
                continue;
            }
            if(const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data))
            {
                const Input::Types::ElementState *sourceState = frame.state(elementEvent->id);
                if(sourceState != nullptr && sourceState->surface == event.surface &&
                   sourceState->reporting == Input::Types::ReportingMode::Relative && sourceState->validity == Input::Types::ValueValidity::Valid &&
                   !std::holds_alternative<bool>(sourceState->value) && !std::holds_alternative<std::monostate>(sourceState->value))
                {
                    // Source-specific relative events may include several reports; the frame state holds their interval sum.
                    Input::Types::Event accumulatedEvent = event;
                    std::get<Input::Types::ElementEvent>(accumulatedEvent.data).value = sourceState->value;
                    Internal::processInputEvent(*state_, accumulatedEvent, devices, !discontinuity);
                    continue;
                }
            }
            Internal::processInputEvent(*state_, event, devices, !discontinuity);
        }

        // Restore current absolute samples after binding changes, reconnects, and incomplete frames.
        Internal::synchronizeAbsoluteControlStates(
            *state_,
            state_->pendingLatestElementStates,
            state_->pendingLatestControlStates,
            descriptorStateChanged || connectionStateChanged || discontinuity);
        Internal::updateBindingTransitions(*state_, frame.sequence(), false);

        Internal::updateBindingTransitions(*state_, 0, !discontinuity);
        Internal::refreshAllActions(*state_);

        // Active callbacks run once after the frame's changes have been applied.
        for(std::size_t index = 0; index < state_->actions.size(); ++index)
        {
            if(!state_->actions[index].active)
            {
                continue;
            }

            const ActionDefinition &action = state_->map->definition.actions[index];
            if(action.callbacks.whileActive != nullptr)
            {
                action.callbacks.whileActive(
                    action.callbacks.userData,
                    Types::StateEvent{.action = Types::ActionId{static_cast<std::uint32_t>(index + 1)}, .state = state_->actions[index]});
            }
        }

        if(deviceSnapshotChanged)
        {
            state_->latestDevices.swap(state_->pendingLatestDevices);
        }
        state_->latestElementStates.swap(state_->pendingLatestElementStates);
        state_->latestControlStates.swap(state_->pendingLatestControlStates);
        state_->latestDeviceRevision = frame.deviceRevision();
        state_->hasLatestInputSnapshot = true;
        state_->latestScope = scope;

        return Result<void>::success();
    }

    Result<void> Processor::setContextActive(Types::ContextId context, bool active)
    {
        // Validate the context and reject reentrant changes.
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::NotOpen));
        }
        if(!context.isValid() || context.value > state_->contexts.size())
        {
            return Result<void>::failure(failure(Code::NotFound));
        }

        const std::size_t index = static_cast<std::size_t>(context.value - 1);
        Internal::ContextRuntime &runtime = state_->contexts[index];
        if(runtime.active == active)
        {
            return Result<void>::success();
        }
        if(state_->changingContexts)
        {
            return Result<void>::failure(failure(Code::ResourceBusy));
        }
        if(active && state_->contextSequence == std::numeric_limits<std::uint64_t>::max())
        {
            return Result<void>::failure(failure(Code::SizeLimitExceeded));
        }

        runtime.active = active;
        if(active)
        {
            runtime.activationOrder = ++state_->contextSequence;
        }

        struct ContextChangeGuard
        {
            bool &changing;
            explicit ContextChangeGuard(bool &value) noexcept
                : changing(value)
            {
                changing = true;
            }
            ~ContextChangeGuard()
            {
                changing = false;
            }
        } guard{state_->changingContexts};

        // Apply context precedence and clear state from newly inactive contexts.
        Internal::updateEffectiveContexts(*state_);
        Internal::refreshAllActions(*state_);
        return Result<void>::success();
    }
} // namespace GameWIP::Action
