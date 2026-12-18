/// @file action_reports.cpp
/// @brief Reports requested Action profile diagnostics.

#include "runtime/actions/action_reports.h"

#include "runtime/diagnostics/action_bindings.h"

namespace GameWIP::Game::Runtime::Internal
{
    void reportActionRequests(RuntimeActions &actions)
    {
        if(actions.takeBindingReportRequest())
        {
            GameWIP::Game::RuntimeDiagnostics::logActionBindings(actions.bindings());
        }
    }
} // namespace GameWIP::Game::Runtime::Internal
