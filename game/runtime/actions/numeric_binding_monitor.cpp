/// @file numeric_binding_monitor.cpp
/// @brief Implements the private runtime numeric-binding monitor.

#include "runtime/actions/numeric_binding_monitor.h"

#include "runtime/diagnostics/input/event_format.h"
#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"

#include "logger/logging.h"

#include <algorithm>
#include <format>
#include <string>
#include <string_view>

namespace GameWIP::Game::Runtime::Internal
{
    namespace Diagnostics = GameWIP::Game::RuntimeDiagnostics;
    namespace InputFormat = GameWIP::Game::RuntimeDiagnostics::InputEventFormat;
    namespace Logger = GameWIP::Logger;
    namespace Progress = GameWIP::Desktop::Types::Dialogs::Progress;
    using LogArea = GameWIP::Game::Logging::Area;

    namespace
    {
        [[nodiscard]] std::string bindingControlName(const Action::Types::Binding::Info &binding)
        {
            const Action::Types::Binding::ControlSelector *control = nullptr;
            if(const auto *value = std::get_if<Action::Types::Binding::Value>(&binding.definition.source); value != nullptr)
            {
                control = &value->control;
            }
            else if(const auto *threshold = std::get_if<Action::Types::Binding::Threshold>(&binding.definition.source); threshold != nullptr)
            {
                control = &threshold->control;
            }
            if(control == nullptr)
            {
                return "numeric control";
            }

            const Action::Types::Binding::ElementSelector &element = control->element;
            if(element.standard.has_value())
            {
                return InputFormat::controlName(*element.standard);
            }
            if(element.hid.has_value())
            {
                return InputFormat::controlName(*element.hid);
            }
            if(element.persistentKey.has_value())
            {
                return *element.persistentKey;
            }
            return "numeric control";
        }

        [[nodiscard]] std::string_view bindingStatusName(Action::Types::Binding::Status status) noexcept
        {
            using BindingStatus = Action::Types::Binding::Status;
            switch(status)
            {
            case BindingStatus::Ready:
                return "Ready";
            case BindingStatus::Disabled:
                return "Disabled";
            case BindingStatus::ContextInactive:
                return "Context inactive";
            case BindingStatus::DeviceUnavailable:
                return "Device unavailable";
            case BindingStatus::ControlUnavailable:
                return "Control unavailable";
            case BindingStatus::WeakIdentity:
                return "Weak identity";
            case BindingStatus::Ambiguous:
                return "Ambiguous";
            case BindingStatus::Shadowed:
                return "Shadowed";
            }
            return "Unknown";
        }

        [[nodiscard]] std::string monitorMessage(
            const RuntimeActions &actions,
            Action::Types::Binding::Id binding,
            std::string_view actionKey,
            std::string_view controlName)
        {
            const Action::Types::ActionState *state = actionKey == "test.button"   ? actions.buttonTestState()
                                                      : actionKey == "test.scalar" ? actions.scalarTestState()
                                                                                   : actions.vector2TestState();
            const std::string value = state == nullptr ? "unavailable" : InputFormat::value(state->value);
            return std::format(
                "Control: {}\nBinding: {}\nAction value: {}\nClose or cancel this window to stop monitoring.",
                controlName,
                bindingStatusName(actions.bindingStatus(binding)),
                value);
        }
    } // namespace

    // ------------------------------------------------------------
    // Numeric binding monitor lifecycle
    // ------------------------------------------------------------

    void NumericBindingMonitor::open(GameWIP::Desktop::Window &window, const RuntimeActions &actions, const Action::Types::Binding::Info &binding)
    {
        binding_ = binding.id;
        actionKey_ = binding.definition.actionKey;
        controlName_ = bindingControlName(binding);
        nextUpdate_ = std::chrono::steady_clock::now();
        if(dialog_.isOpen())
        {
            return;
        }

        const std::string message = monitorMessage(actions, binding.id, actionKey_, controlName_);
        const auto openStatus = dialog_.open({
            .owner = &window,
            .title = "GameWIP Input Monitor",
            .heading = "Numeric binding active",
            .message = message,
            .presentationMode = Progress::Mode::Indeterminate,
            .cancelable = true,
            .blocksOwner = false,
        });
        if(!openStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not open the numeric value monitor", openStatus.status());
            binding_.reset();
            actionKey_.clear();
            controlName_.clear();
            return;
        }

        Logger::info(LogArea::Runtime, "Numeric value monitor opened; close it to stop monitoring");
    }

    void NumericBindingMonitor::update(const RuntimeActions &actions)
    {
        if(!dialog_.isOpen() || !binding_.has_value())
        {
            return;
        }

        const auto bindings = actions.bindings();
        const auto currentBinding = std::find_if(
            bindings.begin(),
            bindings.end(),
            [this](const Action::Types::Binding::Info &candidate)
            {
                return candidate.id == *binding_;
            });
        if(currentBinding == bindings.end() || dialog_.hasCancelRequest())
        {
            close();
            return;
        }

        const auto now = std::chrono::steady_clock::now();
        if(now < nextUpdate_)
        {
            return;
        }
        nextUpdate_ = now + std::chrono::milliseconds(100);

        const std::string message = monitorMessage(actions, *binding_, actionKey_, controlName_);
        const auto updateStatus = dialog_.setMessage(message);
        if(!updateStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not update the numeric value monitor", updateStatus.status());
            close();
        }
    }

    void NumericBindingMonitor::close()
    {
        if(!dialog_.isOpen())
        {
            binding_.reset();
            actionKey_.clear();
            controlName_.clear();
            return;
        }

        const auto closeStatus = dialog_.close();
        if(!closeStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not close the numeric value monitor", closeStatus.status());
            return;
        }

        binding_.reset();
        actionKey_.clear();
        controlName_.clear();
        Logger::debug(LogArea::Runtime, "Numeric value monitor closed");
    }
} // namespace GameWIP::Game::Runtime::Internal
