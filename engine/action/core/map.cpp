/// @file map.cpp
/// @brief Validates and stores action maps and profile definitions.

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

    Result<Map> Map::create(MapDefinition definition)
    {
        if(definition.contexts.size() >= std::numeric_limits<std::uint32_t>::max() ||
           definition.actions.size() >= std::numeric_limits<std::uint32_t>::max())
        {
            return Result<Map>::failure(failure(Code::SizeLimitExceeded));
        }

        if(const Status status = Internal::Helpers::validateMap(definition); !status.ok())
        {
            return Result<Map>::failure(status);
        }

        try
        {
            auto state = std::make_shared<Internal::MapState>();
            state->definition = std::move(definition);
            state->actionContexts.reserve(state->definition.actions.size());
            for(const ActionDefinition &action : state->definition.actions)
            {
                std::vector<Types::ContextId> contexts{};
                contexts.reserve(action.contexts.size());
                for(const std::string &key : action.contexts)
                {
                    const auto context = Internal::Helpers::contextIndex(*state, key);
                    if(!context.has_value())
                    {
                        return Result<Map>::failure(failure(Code::InvalidData));
                    }
                    contexts.push_back(Types::ContextId{static_cast<std::uint32_t>(*context + 1)});
                }
                state->actionContexts.push_back(std::move(contexts));
            }
            return Result<Map>::success(Map{std::move(state)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<Map>::failure(failure(Code::OutOfMemory));
        }
    }

    const MapDefinition &Map::definition() const noexcept
    {
        static const MapDefinition empty{};
        return state_ == nullptr ? empty : state_->definition;
    }

    std::optional<Types::ActionId> Map::findAction(std::string_view key) const noexcept
    {
        if(state_ == nullptr)
        {
            return std::nullopt;
        }

        const auto index = Internal::Helpers::actionIndex(*state_, key);
        return index.has_value() ? std::optional<Types::ActionId>{Types::ActionId{static_cast<std::uint32_t>(*index + 1)}} : std::nullopt;
    }

    std::optional<Types::ContextId> Map::findContext(std::string_view key) const noexcept
    {
        if(state_ == nullptr)
        {
            return std::nullopt;
        }

        const auto index = Internal::Helpers::contextIndex(*state_, key);
        return index.has_value() ? std::optional<Types::ContextId>{Types::ContextId{static_cast<std::uint32_t>(*index + 1)}} : std::nullopt;
    }

    Result<Profile> Map::makeDefaultProfile() const
    {
        return makeProfile(definition().bindings);
    }

    Result<Profile> Map::makeProfile(std::span<const Types::Binding::Definition> bindings) const
    {
        if(state_ == nullptr)
        {
            return Result<Profile>::failure(failure(Code::NotOpen));
        }
        if(bindings.size() >= std::numeric_limits<std::uint32_t>::max())
        {
            return Result<Profile>::failure(failure(Code::SizeLimitExceeded));
        }

        try
        {
            auto profile = std::make_unique<Internal::ProfileState>();
            profile->map = state_;
            profile->bindings.reserve(bindings.size());

            for(const Types::Binding::Definition &definition : bindings)
            {
                if(const Status status = Internal::Helpers::validateBinding(*state_, definition); !status.ok())
                {
                    return Result<Profile>::failure(status);
                }

                profile->bindings.push_back({
                    .id = Types::Binding::Id{profile->nextBindingId++},
                    .definition = definition,
                });
            }

            return Result<Profile>::success(Profile{std::move(profile)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<Profile>::failure(failure(Code::OutOfMemory));
        }
    }

    Result<Profile> Map::makeProfile(const ProfileData &data) const
    {
        if(state_ == nullptr)
        {
            return Result<Profile>::failure(failure(Code::NotOpen));
        }
        if(data.bindings.size() >= std::numeric_limits<std::uint32_t>::max())
        {
            return Result<Profile>::failure(failure(Code::SizeLimitExceeded));
        }

        try
        {
            auto profile = std::make_unique<Internal::ProfileState>();
            profile->map = state_;
            profile->bindings.reserve(data.bindings.size());

            for(const SavedBinding &binding : data.bindings)
            {
                if(const Status status = Internal::Helpers::validateBinding(*state_, binding.definition); !status.ok())
                {
                    return Result<Profile>::failure(status);
                }

                profile->bindings.push_back({
                    .id = Types::Binding::Id{profile->nextBindingId++},
                    .definition = binding.definition,
                    .enabled = binding.enabled,
                });
            }

            return Result<Profile>::success(Profile{std::move(profile)});
        }
        catch(const std::bad_alloc &)
        {
            return Result<Profile>::failure(failure(Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Action
