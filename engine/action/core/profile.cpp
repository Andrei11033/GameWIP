/// @file profile.cpp
/// @brief Edits validated binding profiles.

#include "action/action.h"

#include "action/internal/action_state.h"
#include "action/internal/helpers/action_helpers.h"
#include "status/result.h"

#include <algorithm>
#include <limits>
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

    Profile::Profile() noexcept = default;

    Profile::Profile(std::unique_ptr<Internal::ProfileState> state) noexcept
        : state_(std::move(state))
    {
    }

    Profile::Profile(const Profile &other)
    {
        if(other.state_ != nullptr)
        {
            state_ = std::make_unique<Internal::ProfileState>(*other.state_);
        }
    }

    Profile &Profile::operator=(const Profile &other)
    {
        if(this != &other)
        {
            Profile copy(other);
            state_.swap(copy.state_);
        }
        return *this;
    }

    Profile::Profile(Profile &&) noexcept = default;
    Profile &Profile::operator=(Profile &&) noexcept = default;
    Profile::~Profile() = default;

    std::span<const Types::Binding::Info> Profile::bindings() const noexcept
    {
        return state_ == nullptr ? std::span<const Types::Binding::Info>{} : std::span<const Types::Binding::Info>{state_->bindings};
    }

    Result<ProfileData> Profile::data() const
    {
        if(state_ == nullptr || state_->map == nullptr)
        {
            return Result<ProfileData>::failure(failure(Code::NotOpen));
        }

        try
        {
            ProfileData result;
            result.bindings.reserve(state_->bindings.size());
            for(const Types::Binding::Info &binding : state_->bindings)
            {
                result.bindings.push_back({.definition = binding.definition, .enabled = binding.enabled});
            }
            return Result<ProfileData>::success(std::move(result));
        }
        catch(const std::bad_alloc &)
        {
            return Result<ProfileData>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<std::vector<Types::Binding::Id>> Profile::findBindingsForAction(std::string_view actionKey) const
    {
        std::vector<Types::Binding::Id> result;

        if(!state_ || state_->map == nullptr)
        {
            return Result<std::vector<Types::Binding::Id>>::failure(failure(Code::NotOpen));
        }

        try
        {
            for(const Types::Binding::Info &binding : state_->bindings)
            {
                if(binding.definition.actionKey == actionKey && binding.id.isValid())
                {
                    result.push_back(binding.id);
                }
            }

            return Result<std::vector<Types::Binding::Id>>::success(std::move(result));
        }
        catch(const std::bad_alloc &)
        {
            return Result<std::vector<Types::Binding::Id>>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<Types::Binding::Id> Profile::addBinding(Types::Binding::Definition binding)
    {
        if(state_ == nullptr || state_->map == nullptr)
        {
            return Result<Types::Binding::Id>::failure(failure(Code::NotOpen));
        }
        if(state_->nextBindingId == 0)
        {
            return Result<Types::Binding::Id>::failure(failure(Code::SizeLimitExceeded));
        }
        if(const Status status = Internal::Helpers::validateBinding(*state_->map, binding); !status.ok())
        {
            return Result<Types::Binding::Id>::failure(status);
        }

        try
        {
            const Types::Binding::Id id{state_->nextBindingId};
            state_->bindings.push_back({.id = id, .definition = std::move(binding)});
            ++state_->nextBindingId;
            return Result<Types::Binding::Id>::success(id);
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::Binding::Id>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<void> Profile::replaceBinding(Types::Binding::Id id, Types::Binding::Definition binding)
    {
        if(state_ == nullptr || state_->map == nullptr)
        {
            return Result<void>::failure(failure(Code::NotOpen));
        }

        const auto index = Internal::Helpers::bindingIndex(*state_, id);
        if(!index.has_value())
        {
            return Result<void>::failure(failure(Code::NotFound));
        }
        if(const Status status = Internal::Helpers::validateBinding(*state_->map, binding); !status.ok())
        {
            return Result<void>::failure(status);
        }

        state_->bindings[*index].definition = std::move(binding);
        return Result<void>::success();
    }

    Result<void> Profile::removeBinding(Types::Binding::Id id) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::NotOpen));
        }

        const auto index = Internal::Helpers::bindingIndex(*state_, id);
        if(!index.has_value())
        {
            return Result<void>::failure(failure(Code::NotFound));
        }

        state_->bindings.erase(state_->bindings.begin() + static_cast<std::ptrdiff_t>(*index));
        return Result<void>::success();
    }

    Result<void> Profile::setBindingEnabled(Types::Binding::Id id, bool enabled) noexcept
    {
        if(state_ == nullptr)
        {
            return Result<void>::failure(failure(Code::NotOpen));
        }

        const auto index = Internal::Helpers::bindingIndex(*state_, id);
        if(!index.has_value())
        {
            return Result<void>::failure(failure(Code::NotFound));
        }

        state_->bindings[*index].enabled = enabled;
        return Result<void>::success();
    }

    void Profile::clearBindings() noexcept
    {
        if(state_ != nullptr)
        {
            std::vector<Types::Binding::Info>{}.swap(state_->bindings);
        }
    }

    BindingBuilder Profile::bind(std::string_view actionKey)
    {
        return BindingBuilder(*this, actionKey);
    }

    BindingBuilder::BindingBuilder(Profile &profile, std::string_view actionKey)
        : profile_(&profile)
    {
        if(profile.state_ == nullptr || profile.state_->map == nullptr)
        {
            return;
        }

        if(const auto action = Internal::Helpers::actionIndex(*profile.state_->map, actionKey); action.has_value())
        {
            action_ = Types::ActionId{static_cast<std::uint32_t>(*action + 1)};
        }
    }

    BindingBuilder::BindingBuilder(BindingBuilder &&other) noexcept
        : profile_(std::exchange(other.profile_, nullptr))
        , action_(std::exchange(other.action_, Types::ActionId{}))
        , source_(std::move(other.source_))
        , committed_(std::exchange(other.committed_, true))
    {
    }

    BindingBuilder &BindingBuilder::operator=(BindingBuilder &&other) noexcept
    {
        if(this != &other)
        {
            profile_ = std::exchange(other.profile_, nullptr);
            action_ = std::exchange(other.action_, Types::ActionId{});
            source_ = std::move(other.source_);
            committed_ = std::exchange(other.committed_, true);
        }
        return *this;
    }

    BindingBuilder::~BindingBuilder() = default;

    BindingBuilder &BindingBuilder::chord(
        std::span<const Types::Binding::ControlSelector> controls,
        Types::Binding::Gesture gesture,
        Types::Binding::ChordOrderPolicy orderPolicy)
    {
        source_ = ChordView{.controls = controls, .gesture = gesture, .orderPolicy = orderPolicy};
        return *this;
    }

    BindingBuilder &BindingBuilder::threshold(
        Types::Binding::ControlSelector control,
        Types::Binding::AxisThreshold threshold,
        Types::Binding::Gesture gesture)
    {
        source_ = Types::Binding::Threshold{
            .control = std::move(control),
            .threshold = threshold,
            .gesture = gesture,
        };
        return *this;
    }

    BindingBuilder &BindingBuilder::value(
        Types::Binding::ControlSelector control,
        std::uint8_t sourceComponent,
        Types::ActionComponent target,
        Types::Binding::ValueSettings settings)
    {
        source_ = Types::Binding::Value{
            .control = std::move(control),
            .sourceComponent = sourceComponent,
            .target = target,
            .settings = settings,
        };
        return *this;
    }

    BindingBuilder &BindingBuilder::text()
    {
        source_ = Types::Binding::Text{};
        return *this;
    }

    Result<Types::Binding::Id> BindingBuilder::commit()
    {
        if(committed_ || profile_ == nullptr)
        {
            return Result<Types::Binding::Id>::failure(failure(Code::AlreadyExists));
        }

        try
        {
            if(profile_->state_ == nullptr || profile_->state_->map == nullptr)
            {
                return Result<Types::Binding::Id>::failure(failure(Code::NotOpen));
            }
            if(!action_.isValid())
            {
                return Result<Types::Binding::Id>::failure(failure(Code::NotFound));
            }

            const MapDefinition &map = profile_->state_->map->definition;
            if(action_.value > map.actions.size())
            {
                return Result<Types::Binding::Id>::failure(failure(Code::NotFound));
            }

            Types::Binding::Definition definition{
                .actionKey = map.actions[static_cast<std::size_t>(action_.value - 1)].key,
            };

            if(const auto *chord = std::get_if<ChordView>(&source_); chord != nullptr)
            {
                Types::Binding::Chord binding{};
                binding.controls.assign(chord->controls.begin(), chord->controls.end());
                binding.gesture = chord->gesture;
                binding.orderPolicy = chord->orderPolicy;
                definition.source = std::move(binding);
            }
            else if(const auto *threshold = std::get_if<Types::Binding::Threshold>(&source_); threshold != nullptr)
            {
                definition.source = *threshold;
            }
            else if(const auto *value = std::get_if<Types::Binding::Value>(&source_); value != nullptr)
            {
                definition.source = *value;
            }
            else if(const auto *text = std::get_if<Types::Binding::Text>(&source_); text != nullptr)
            {
                definition.source = *text;
            }
            else
            {
                return Result<Types::Binding::Id>::failure(failure(Code::InvalidArgument));
            }

            Result<Types::Binding::Id> result = profile_->addBinding(std::move(definition));
            committed_ = result.ok();
            return result;
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::Binding::Id>::failure(failure(Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Action
