/// @file processor.cpp
/// @brief Creates and configures Action processors.

#include "action/action.h"

#include "action/internal/action_state.h"
#include "action/internal/helpers/action_helpers.h"
#include "action/internal/processor_helpers.h"
#include "status/result.h"

#include <algorithm>
#include <new>
#include <utility>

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

    Processor::Processor() noexcept = default;

    Processor::Processor(std::unique_ptr<Internal::ProcessorState> state) noexcept
        : state_(std::move(state))
    {
    }

    Processor::Processor(Processor &&) noexcept = default;
    Processor &Processor::operator=(Processor &&) noexcept = default;
    Processor::~Processor() = default;

    Result<Processor> Processor::create(const Map &map, Profile profile)
    {
        if(map.state_ == nullptr || profile.state_ == nullptr || profile.state_->map != map.state_)
        {
            return Result<Processor>::failure(failure(Code::InvalidArgument));
        }

        try
        {
            auto state = std::make_unique<Internal::ProcessorState>();
            state->map = map.state_;
            state->profile = std::move(profile);
            state->profileState = state->profile.state_.get();
            state->actions.resize(state->map->definition.actions.size());
            state->contexts.resize(state->map->definition.contexts.size());
            state->bindings.reserve(state->profile.state_->bindings.size());

            // Give typed actions their neutral value before the first frame.
            for(std::size_t index = 0; index < state->actions.size(); ++index)
            {
                switch(state->map->definition.actions[index].kind)
                {
                case Types::ActionKind::Button:
                    state->actions[index].value = false;
                    break;
                case Types::ActionKind::Scalar:
                    state->actions[index].value = 0.0F;
                    break;
                case Types::ActionKind::Vector2:
                    state->actions[index].value = Types::Vector2{};
                    break;
                case Types::ActionKind::Value:
                case Types::ActionKind::Text:
                    break;
                }
            }

            // Initialize contexts from their declared defaults.
            for(std::size_t index = 0; index < state->contexts.size(); ++index)
            {
                state->contexts[index].active = state->map->definition.contexts[index].activeByDefault;
            }
            Internal::updateEffectiveContexts(*state);

            // Create one runtime record for every profile binding.
            for(const Types::Binding::Info &binding : state->profile.state_->bindings)
            {
                state->bindings.push_back({.id = binding.id});
            }

            return Result<Processor>::success(Processor{std::move(state)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<Processor>::failure(failure(Code::OutOfMemory));
        }
    }

    const Types::ActionState *Processor::state(Types::ActionId action) const noexcept
    {
        if(state_ == nullptr || !action.isValid() || action.value > state_->actions.size())
        {
            return nullptr;
        }

        return &state_->actions[static_cast<std::size_t>(action.value - 1)];
    }

    Types::Binding::Status Processor::bindingStatus(Types::Binding::Id binding) const noexcept
    {
        if(state_ == nullptr || state_->profile.state_ == nullptr)
        {
            return Types::Binding::Status::ControlUnavailable;
        }

        const auto index = Internal::Helpers::bindingIndex(*state_->profile.state_, binding);
        if(!index.has_value())
        {
            return Types::Binding::Status::ControlUnavailable;
        }

        const Types::Binding::Info &info = state_->profile.state_->bindings[*index];
        if(!info.enabled)
        {
            return Types::Binding::Status::Disabled;
        }

        const auto action = Internal::Helpers::actionIndex(*state_->map, info.definition.actionKey);
        if(!action.has_value() || !Internal::Helpers::actionContextEffective(*state_, *action))
        {
            return Types::Binding::Status::ContextInactive;
        }

        if(*index >= state_->bindings.size())
        {
            return Types::Binding::Status::ControlUnavailable;
        }

        const Internal::BindingRuntime &runtime = state_->bindings[*index];
        if(std::holds_alternative<Types::Binding::Chord>(info.definition.source))
        {
            return runtime.status == Types::Binding::Status::Ready && runtime.chord.shadowed ? Types::Binding::Status::Shadowed : runtime.status;
        }
        return runtime.status;
    }

    Result<Types::Binding::RuntimeState> Processor::bindingState(Types::Binding::Id binding) const noexcept
    {
        if(state_ == nullptr || state_->profile.state_ == nullptr)
        {
            return Result<Types::Binding::RuntimeState>::failure(failure(Code::NotOpen));
        }

        const auto index = Internal::Helpers::bindingIndex(*state_->profile.state_, binding);
        if(!index.has_value() || *index >= state_->bindings.size())
        {
            return Result<Types::Binding::RuntimeState>::failure(failure(Code::NotFound));
        }

        const Internal::BindingRuntime &runtime = state_->bindings[*index];
        const Types::Binding::Info &info = state_->profile.state_->bindings[*index];
        const bool chordBinding = std::holds_alternative<Types::Binding::Chord>(info.definition.source);
        Types::Binding::RuntimeState result{
            .status = bindingStatus(binding),
            .matchedDeviceCount = chordBinding ? runtime.chordMatchedDevices.size() : runtime.devices.size(),
        };
        if(chordBinding)
        {
            result.rawActive = runtime.chord.rawActive;
            result.active = runtime.chord.active;
            if(runtime.chord.active || runtime.chord.shadowed)
            {
                const bool chordActive = runtime.chord.active;
                for(const Input::Types::DeviceId device : runtime.chordMatchedDevices)
                {
                    const bool hasActiveControl = std::any_of(
                        runtime.controls.begin(),
                        runtime.controls.end(),
                        [device, chordActive](const Internal::ResolvedControl &control)
                        {
                            return control.ref.device == device && control.active && (!chordActive || control.armed);
                        });
                    if(hasActiveControl)
                    {
                        if(chordActive)
                        {
                            ++result.activeDeviceCount;
                        }
                        else
                        {
                            ++result.shadowedDeviceCount;
                        }
                    }
                }
            }
            return Result<Types::Binding::RuntimeState>::success(result);
        }
        for(const Internal::BindingDeviceRuntime &device : runtime.devices)
        {
            result.activeDeviceCount += static_cast<std::size_t>(device.active);
            result.rawActive |= device.rawActive;
        }
        result.active = result.activeDeviceCount != 0;
        return Result<Types::Binding::RuntimeState>::success(result);
    }

    Result<void> Processor::setBindingCaptureActive(bool active)
    {
        if(state_ == nullptr || state_->map == nullptr)
        {
            return Result<void>::failure(failure(Code::NotOpen));
        }

        const auto context = std::find_if(
            state_->map->definition.contexts.begin(),
            state_->map->definition.contexts.end(),
            [](const ContextDefinition &candidate)
            {
                return candidate.bindingCapture;
            });
        if(context == state_->map->definition.contexts.end())
        {
            return Result<void>::failure(failure(Code::NotFound));
        }

        const auto index = static_cast<std::size_t>(context - state_->map->definition.contexts.begin());
        if(active && state_->contexts[index].active)
        {
            return Result<void>::failure(failure(Code::ResourceBusy));
        }
        return setContextActive(Types::ContextId{static_cast<std::uint32_t>(index + 1)}, active);
    }

    Result<Types::Binding::EditResult> Processor::bind(Types::Binding::Definition definition, Types::Binding::EditMode mode)
    {
        if(state_ == nullptr || state_->profile.state_ == nullptr ||
           (mode != Types::Binding::EditMode::Replace && mode != Types::Binding::EditMode::Add))
        {
            return Result<Types::Binding::EditResult>::failure(failure(Code::InvalidArgument));
        }
        if(state_->updating || state_->changingContexts)
        {
            return Result<Types::Binding::EditResult>::failure(failure(Code::ResourceBusy));
        }

        try
        {
            Profile profile = state_->profile;
            std::size_t removedBindingCount = 0;
            if(mode == Types::Binding::EditMode::Replace)
            {
                for(std::size_t index = profile.bindings().size(); index > 0; --index)
                {
                    const Types::Binding::Info &binding = profile.bindings()[index - 1];
                    if(binding.definition.actionKey == definition.actionKey)
                    {
                        const auto removeStatus = profile.removeBinding(binding.id);
                        if(!removeStatus.ok())
                        {
                            return Result<Types::Binding::EditResult>::failure(removeStatus.status());
                        }
                        ++removedBindingCount;
                    }
                }
            }

            const auto addStatus = profile.addBinding(std::move(definition));
            if(!addStatus.ok())
            {
                return Result<Types::Binding::EditResult>::failure(addStatus.status());
            }

            const auto applyStatus = applyProfile(std::move(profile));
            if(!applyStatus.ok())
            {
                return Result<Types::Binding::EditResult>::failure(applyStatus.status());
            }

            return Result<Types::Binding::EditResult>::success({
                .id = addStatus.value(),
                .mode = mode,
                .removedBindingCount = removedBindingCount,
            });
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::Binding::EditResult>::failure(failure(Code::OutOfMemory));
        }
    }

    bool Processor::wantsTextInput() const noexcept
    {
        if(state_ == nullptr || state_->profile.state_ == nullptr)
        {
            return false;
        }

        for(std::size_t index = 0; index < state_->profile.state_->bindings.size(); ++index)
        {
            const Types::Binding::Info &binding = state_->profile.state_->bindings[index];
            if(!binding.enabled || !std::holds_alternative<Types::Binding::Text>(binding.definition.source))
            {
                continue;
            }

            const auto action = Internal::Helpers::actionIndex(*state_->map, binding.definition.actionKey);
            if(action.has_value() && Internal::Helpers::actionContextEffective(*state_, *action))
            {
                return true;
            }
        }

        return false;
    }

    Result<void> Processor::applyProfile(Profile profile)
    {
        if(state_ == nullptr || profile.state_ == nullptr || profile.state_->map != state_->map)
        {
            return Result<void>::failure(failure(Code::InvalidArgument));
        }
        if(state_->updating || state_->changingContexts)
        {
            return Result<void>::failure(failure(Code::ResourceBusy));
        }

        try
        {
            std::vector<Internal::BindingRuntime> bindings{};
            bindings.reserve(profile.state_->bindings.size());

            // Preserve runtime state only when a binding and its enabled state are unchanged.
            for(const Types::Binding::Info &next : profile.state_->bindings)
            {
                const auto oldIndex = Internal::Helpers::bindingIndex(*state_->profile.state_, next.id);
                if(oldIndex.has_value())
                {
                    const Types::Binding::Info &old = state_->profile.state_->bindings[*oldIndex];
                    if(old.enabled == next.enabled && old.definition == next.definition && *oldIndex < state_->bindings.size())
                    {
                        bindings.push_back(state_->bindings[*oldIndex]);
                        continue;
                    }
                }

                bindings.push_back({.id = next.id});
            }

            state_->bindings = std::move(bindings);
            state_->eventRoutesDirty = true;
            state_->profile = std::move(profile);
            state_->profileState = state_->profile.state_.get();

            // Resolve edited bindings against the last known Input snapshot so status and held
            // action state do not remain stale until another frame arrives.
            if(state_->hasLatestInputSnapshot)
            {
                Internal::resolveBindings(*state_, state_->latestDevices, state_->latestDeviceRevision);
                Internal::synchronizeAbsoluteControlStates(*state_, state_->latestElementStates, state_->latestControlStates, true);
                Internal::updateBindingTransitions(*state_, 0, false);
                Internal::refreshAllActions(*state_);
            }
            return Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return Result<void>::failure(failure(Code::OutOfMemory));
        }
    }

    const Profile &Processor::profile() const noexcept
    {
        static const Profile empty{};
        return state_ == nullptr ? empty : state_->profile;
    }
} // namespace GameWIP::Action
