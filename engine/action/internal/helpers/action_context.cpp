/// @file action_context.cpp
/// @brief Resolves action context membership for processor operations.

#include "action/internal/helpers/action_helpers.h"

#include <algorithm>
#include <cstdint>

namespace GameWIP::Action::Internal::Helpers
{
    bool actionContextEffective(const ProcessorState &state, std::size_t action) noexcept
    {
        if(state.map == nullptr || action >= state.map->actionContexts.size())
        {
            return false;
        }

        for(const Types::ContextId context : state.map->actionContexts[action])
        {
            if(context.isValid() && context.value <= state.contexts.size() && state.contexts[context.value - 1].effective)
            {
                return true;
            }
        }
        return false;
    }

    bool actionsShareEffectiveContext(const ProcessorState &state, std::size_t first, std::size_t second) noexcept
    {
        if(state.map == nullptr || first >= state.map->actionContexts.size() || second >= state.map->actionContexts.size())
        {
            return false;
        }

        const auto &firstContexts = state.map->actionContexts[first];
        const auto &secondContexts = state.map->actionContexts[second];
        for(const Types::ContextId context : firstContexts)
        {
            if(!context.isValid() || context.value > state.contexts.size() || !state.contexts[context.value - 1].effective)
            {
                continue;
            }
            if(std::find(secondContexts.begin(), secondContexts.end(), context) != secondContexts.end())
            {
                return true;
            }
        }
        return false;
    }
} // namespace GameWIP::Action::Internal::Helpers
