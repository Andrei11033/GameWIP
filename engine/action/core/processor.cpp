/// @file processor.cpp
/// @brief Creates and configures Action processors.

#include "action/action.h"

#include "action/internal/action_state.h"
#include "action/internal/helpers/action_helpers.h"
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

        void initializeEffectiveContexts(Internal::ProcessorState &state)
        {
            const auto &definitions = state.map->definition.contexts;
            std::optional<std::size_t> exclusive{};

            for(std::size_t index = 0; index < definitions.size(); ++index)
            {
                if(!state.contexts[index].active || definitions[index].mode != Types::ContextMode::Exclusive)
                {
                    continue;
                }

                if(!exclusive.has_value() || definitions[index].priority > definitions[*exclusive].priority)
                {
                    exclusive = index;
                }
            }

            for(std::size_t index = 0; index < definitions.size(); ++index)
            {
                const bool enabled = state.contexts[index].active;
                state.contexts[index].effective =
                    enabled &&
                    (!exclusive.has_value() || index == *exclusive ||
                     (definitions[index].mode == Types::ContextMode::Overlay && definitions[index].priority >= definitions[*exclusive].priority));
            }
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
            initializeEffectiveContexts(*state);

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

        const auto context = Internal::Helpers::contextIndex(*state_->map, info.definition.contextKey);
        if(!context.has_value() || !state_->contexts[*context].effective)
        {
            return Types::Binding::Status::ContextInactive;
        }

        if(*index >= state_->bindings.size())
        {
            return Types::Binding::Status::ControlUnavailable;
        }

        const Internal::BindingRuntime &runtime = state_->bindings[*index];
        if(runtime.status == Types::Binding::Status::Ready && !runtime.devices.empty() &&
           std::all_of(
               runtime.devices.begin(),
               runtime.devices.end(),
               [](const Internal::BindingDeviceRuntime &device)
               {
                   return device.shadowed;
               }))
        {
            return Types::Binding::Status::Shadowed;
        }
        return runtime.status;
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

            const auto context = Internal::Helpers::contextIndex(*state_->map, binding.definition.contextKey);
            if(context.has_value() && state_->contexts[*context].effective)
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
            state_->profile = std::move(profile);
            state_->profileState = state_->profile.state_.get();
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
