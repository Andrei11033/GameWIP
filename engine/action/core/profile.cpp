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

    std::span<const Types::BindingInfo> Profile::bindings() const noexcept
    {
        return state_ == nullptr ? std::span<const Types::BindingInfo>{} : std::span<const Types::BindingInfo>{state_->bindings};
    }

    Result<Types::BindingId> Profile::addBinding(Types::BindingDefinition binding)
    {
        if(state_ == nullptr || state_->map == nullptr)
        {
            return Result<Types::BindingId>::failure(failure(Code::NotOpen));
        }
        if(state_->nextBindingId == 0)
        {
            return Result<Types::BindingId>::failure(failure(Code::SizeLimitExceeded));
        }
        if(const Status status = Internal::Helpers::validateBinding(*state_->map, binding); !status.ok())
        {
            return Result<Types::BindingId>::failure(status);
        }

        try
        {
            const Types::BindingId id{state_->nextBindingId};
            state_->bindings.push_back({.id = id, .definition = std::move(binding)});
            ++state_->nextBindingId;
            return Result<Types::BindingId>::success(id);
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::BindingId>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<void> Profile::replaceBinding(Types::BindingId id, Types::BindingDefinition binding)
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

    Result<void> Profile::removeBinding(Types::BindingId id) noexcept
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

    Result<void> Profile::setBindingEnabled(Types::BindingId id, bool enabled) noexcept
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
            state_->bindings.clear();
        }
    }

    BindingBuilder Profile::bind(std::string_view actionKey, std::string_view contextKey)
    {
        return BindingBuilder(*this, actionKey, contextKey);
    }

    BindingBuilder::BindingBuilder(Profile &profile, std::string_view actionKey, std::string_view contextKey)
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
        if(const auto context = Internal::Helpers::contextIndex(*profile.state_->map, contextKey); context.has_value())
        {
            context_ = Types::ContextId{static_cast<std::uint32_t>(*context + 1)};
        }
    }

    BindingBuilder::BindingBuilder(BindingBuilder &&other) noexcept
        : profile_(std::exchange(other.profile_, nullptr))
        , action_(std::exchange(other.action_, Types::ActionId{}))
        , context_(std::exchange(other.context_, Types::ContextId{}))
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
            context_ = std::exchange(other.context_, Types::ContextId{});
            source_ = std::move(other.source_);
            committed_ = std::exchange(other.committed_, true);
        }
        return *this;
    }
    BindingBuilder::~BindingBuilder() = default;

    BindingBuilder &BindingBuilder::chord(std::span<const Types::ControlSelector> controls, Types::Gesture gesture)
    {
        source_ = ChordView{.controls = controls, .gesture = std::move(gesture)};
        return *this;
    }

    BindingBuilder &BindingBuilder::threshold(Types::ControlSelector control, Types::AxisThreshold threshold, Types::Gesture gesture)
    {
        source_ = Types::ThresholdBinding{
            .control = std::move(control),
            .threshold = threshold,
            .gesture = std::move(gesture),
        };
        return *this;
    }

    BindingBuilder &BindingBuilder::value(
        Types::ControlSelector control,
        std::uint8_t sourceComponent,
        Types::ActionComponent target,
        Types::ValueSettings settings)
    {
        source_ = Types::ValueBinding{
            .control = std::move(control),
            .sourceComponent = sourceComponent,
            .target = target,
            .settings = settings,
        };
        return *this;
    }

    BindingBuilder &BindingBuilder::text(std::optional<Input::Types::SurfaceId> surface)
    {
        source_ = Types::TextBinding{.surface = surface};
        return *this;
    }

    Result<Types::BindingId> BindingBuilder::commit()
    {
        if(committed_ || profile_ == nullptr)
        {
            return Result<Types::BindingId>::failure(failure(Code::AlreadyExists));
        }

        try
        {
            if(profile_->state_ == nullptr || profile_->state_->map == nullptr)
            {
                return Result<Types::BindingId>::failure(failure(Code::NotOpen));
            }
            if(!action_.isValid() || !context_.isValid())
            {
                return Result<Types::BindingId>::failure(failure(Code::NotFound));
            }

            const MapDefinition &map = profile_->state_->map->definition;
            if(action_.value > map.actions.size() || context_.value > map.contexts.size())
            {
                return Result<Types::BindingId>::failure(failure(Code::NotFound));
            }

            Types::BindingDefinition definition{
                .actionKey = map.actions[static_cast<std::size_t>(action_.value - 1)].key,
                .contextKey = map.contexts[static_cast<std::size_t>(context_.value - 1)].key,
            };

            if(const auto *chord = std::get_if<ChordView>(&source_); chord != nullptr)
            {
                Types::ChordBinding binding{};
                binding.controls.assign(chord->controls.begin(), chord->controls.end());
                binding.gesture = chord->gesture;
                definition.source = std::move(binding);
            }
            else if(const auto *threshold = std::get_if<Types::ThresholdBinding>(&source_); threshold != nullptr)
            {
                definition.source = *threshold;
            }
            else if(const auto *value = std::get_if<Types::ValueBinding>(&source_); value != nullptr)
            {
                definition.source = *value;
            }
            else if(const auto *text = std::get_if<Types::TextBinding>(&source_); text != nullptr)
            {
                definition.source = *text;
            }
            else
            {
                return Result<Types::BindingId>::failure(failure(Code::InvalidArgument));
            }

            Result<Types::BindingId> result = profile_->addBinding(std::move(definition));
            committed_ = result.ok();
            return result;
        }
        catch(const std::bad_alloc &)
        {
            return Result<Types::BindingId>::failure(failure(Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Action
