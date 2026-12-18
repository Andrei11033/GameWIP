/// @file action_reports.cpp
/// @brief Reports Action capture results, profile edits, and test values.

#include "runtime/actions/action_reports.h"

#include "runtime/diagnostics/action_bindings.h"
#include "runtime/diagnostics/input/event_format.h"
#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"

#include "logger/logging.h"

#include <algorithm>
#include <optional>
#include <string_view>
#include <variant>

namespace GameWIP::Game::Runtime::Internal
{
    namespace Action = GameWIP::Action;
    namespace Diagnostics = GameWIP::Game::RuntimeDiagnostics;
    namespace InputFormat = GameWIP::Game::RuntimeDiagnostics::InputEventFormat;
    namespace Logger = GameWIP::Logger;
    namespace Runtime = GameWIP::Game::Runtime;
    using LogArea = GameWIP::Game::Logging::Area;

    // ------------------------------------------------------------
    // Pending Action reports
    // ------------------------------------------------------------

    ActionReportEffects reportActionRequests(RuntimeActions &actions)
    {
        ActionReportEffects effects{};

        // Report capture progress, test values, and profile inspection requests.
        if(actions.takeCaptureProgressNotice())
        {
            Logger::debug(LogArea::Runtime, "Binding capture detected input; release chord controls or stop moving an axis");
        }

        if(const auto recovery = actions.takeCaptureRecoveryNotice(); recovery.has_value())
        {
            if(*recovery == Runtime::CaptureRecoveryNotice::Paused)
            {
                Logger::warn(LogArea::Runtime, "Binding capture paused after an incomplete Input frame; waiting for fresh input");
            }
            else
            {
                Logger::info(LogArea::Runtime, "Binding capture resumed after Input recovered");
            }
        }

        const Runtime::TestValueChanges changes = actions.takeTestValueChanges();
        if(changes.button)
        {
            const Action::Types::ActionState *state = actions.buttonTestState();
            if(state != nullptr)
            {
                Logger::trace(LogArea::Runtime, "Button test value: {}", Logger::code(InputFormat::value(state->value)));
            }
        }
        if(changes.scalar)
        {
            const Action::Types::ActionState *state = actions.scalarTestState();
            if(state != nullptr)
            {
                Logger::trace(LogArea::Runtime, "Scalar test value: {}", Logger::code(InputFormat::value(state->value)));
            }
        }
        if(changes.vector2)
        {
            const Action::Types::ActionState *state = actions.vector2TestState();
            if(state != nullptr)
            {
                Logger::trace(LogArea::Runtime, "Vector2 test value: {}", Logger::code(InputFormat::value(state->value)));
            }
        }

        if(actions.takeBindingReportRequest())
        {
            Diagnostics::logActionBindings(actions.bindings());
        }

        // Report capture completion and its binding resolution status.
        if(const auto notice = actions.takeCaptureNotice(); notice.has_value())
        {
            using CaptureState = Action::Types::Binding::CaptureState;
            switch(*notice)
            {
            case CaptureState::Captured:
            {
                const std::optional<Runtime::AppliedBinding> applied = actions.takeAppliedBinding();
                if(!applied.has_value())
                {
                    if(const Action::Types::Binding::Captured *captured = actions.capturedControl(); captured != nullptr)
                    {
                        Diagnostics::logCapturedActionControl(*captured);
                    }
                    else
                    {
                        Logger::info(LogArea::Runtime, "Binding capture completed");
                    }
                    break;
                }

                const auto bindings = actions.bindings();
                const auto binding = std::find_if(
                    bindings.begin(),
                    bindings.end(),
                    [&applied](const Action::Types::Binding::Info &candidate)
                    {
                        return candidate.id == applied->id;
                    });
                if(binding == bindings.end())
                {
                    Logger::warn(LogArea::Runtime, "Captured binding is missing from the Action profile");
                    break;
                }

                const bool isTestAction = binding->definition.actionKey == "test.button" || binding->definition.actionKey == "test.scalar" ||
                                          binding->definition.actionKey == "test.vector2";
                if(isTestAction)
                {
                    if(std::holds_alternative<Action::Types::Binding::Value>(binding->definition.source) ||
                       std::holds_alternative<Action::Types::Binding::Threshold>(binding->definition.source))
                    {
                        effects.numericTestBinding = binding->id;
                    }
                    else if(applied->mode == Runtime::BindingEditMode::Replace)
                    {
                        effects.testBindingsReplaced = true;
                    }
                }

                const std::string_view editMode = applied->mode == Runtime::BindingEditMode::Add ? "add" : "replace";
                Diagnostics::logAppliedActionBinding(*binding, editMode, applied->removedBindingCount);
                break;
            }
            case CaptureState::LimitReached:
                Logger::warn(LogArea::Runtime, "Binding capture reached its control limit");
                break;
            case CaptureState::Interrupted:
                Logger::warn(LogArea::Runtime, "Binding capture interrupted by an Input discontinuity");
                break;
            case CaptureState::TimedOut:
                Logger::info(LogArea::Runtime, "Binding capture timed out; profile unchanged");
                break;
            case CaptureState::Cancelled:
                Logger::debug(LogArea::Runtime, "Binding capture cancelled");
                break;
            case CaptureState::Waiting:
            case CaptureState::Collecting:
            case CaptureState::Resynchronizing:
                break;
            }
        }

        if(const auto status = actions.takeCaptureBindingStatus(); status.has_value())
        {
            using BindingStatus = Action::Types::Binding::Status;
            if(*status == BindingStatus::WeakIdentity)
            {
                Logger::warn(LogArea::Runtime, "Binding saved with weak device identity; Action will keep it unresolved");
            }
            else if(*status == BindingStatus::Ambiguous)
            {
                Logger::warn(LogArea::Runtime, "Binding saved with an ambiguous selector; Action will keep it unresolved");
            }
        }

        return effects;
    }
} // namespace GameWIP::Game::Runtime::Internal
