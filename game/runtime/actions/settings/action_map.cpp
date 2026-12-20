/// @file action_map.cpp
/// @brief Defines the runtime's application actions and shortcuts.

#include "runtime/actions/settings/action_map.h"

namespace GameWIP::Game::Runtime::Settings
{
    namespace Action = GameWIP::Action;
    using Action::Types::ActionKind;
    namespace Binding = Action::Types::Binding;

    Action::MapDefinition actionMap(const ActionMapCallbacks &callbacks)
    {
        return {
            // Binding capture temporarily disables normal application actions.
            .contexts =
                {
                    {
                        .key = "primary",
                        .label = "Primary",
                        .priority = 0,
                        .mode = Action::Types::ContextMode::Overlay,
                        .activeByDefault = true,
                    },
                    {
                        .key = "bindingCapture",
                        .label = "Binding Capture",
                        .priority = 100,
                        .mode = Action::Types::ContextMode::Exclusive,
                        .activeByDefault = false,
                        .bindingCapture = true,
                    },
                },

            // Actions provide the runtime's application-level behavior.
            .actions =
                {
                    {
                        .key = "app.exit",
                        .label = "Exit",
                        .kind = ActionKind::Button,
                        .callbacks = callbacks.exit,
                        .contexts = {"primary"},
                    },
                    {
                        .key = "app.logBindings",
                        .label = "Log bindings",
                        .kind = ActionKind::Button,
                        .callbacks = callbacks.report,
                        .contexts = {"primary"},
                    },
                    {
                        .key = "app.rebindBoolean",
                        .label = "Rebind Boolean test",
                        .kind = ActionKind::Button,
                        .callbacks = callbacks.rebindBoolean,
                        .contexts = {"primary"},
                    },
                    {
                        .key = "app.showScalar",
                        .label = "Toggle live input monitor",
                        .kind = ActionKind::Button,
                        .callbacks = callbacks.showScalar,
                        .contexts = {"primary"},
                    },
                    {
                        .key = "app.rebindScalar",
                        .label = "Rebind Scalar test",
                        .kind = ActionKind::Button,
                        .callbacks = callbacks.rebindScalar,
                        .contexts = {"primary"},
                    },
                    {
                        .key = "test.boolean",
                        .label = "Boolean test",
                        .kind = ActionKind::Button,
                        .callbacks = callbacks.booleanTest,
                        .contexts = {"primary"},
                    },
                    {
                        .key = "test.scalar",
                        .label = "Scalar test",
                        .kind = ActionKind::Scalar,
                        .settings = {.clampValue = false},
                        .contexts = {"primary"},
                    },
                },

            // F1 captures a Boolean, F2 captures a numeric control, and F3 toggles the live input monitor.
            .bindings =
                {
                    {
                        .actionKey = "app.exit",
                        .source =
                            Binding::Chord{
                                .controls = {Action::Standard::Key::Escape},
                                .gesture = Binding::Press{},
                            },
                    },
                    {
                        .actionKey = "app.logBindings",
                        .source =
                            Binding::Chord{
                                .controls = {Action::Standard::Key::Enter},
                                .gesture = Binding::Press{},
                            },
                    },
                    {
                        .actionKey = "app.rebindBoolean",
                        .source = Binding::Chord{.controls = {Action::Standard::Key::F1}, .gesture = Binding::Press{}},
                    },
                    {
                        .actionKey = "app.rebindScalar",
                        .source = Binding::Chord{.controls = {Action::Standard::Key::F2}, .gesture = Binding::Press{}},
                    },
                    {
                        .actionKey = "app.showScalar",
                        .source = Binding::Chord{.controls = {Action::Standard::Key::F3}, .gesture = Binding::Press{}},
                    },
                    {
                        .actionKey = "test.boolean",
                        .source = Binding::Chord{.controls = {Action::Standard::Key::Space}, .gesture = Binding::Press{}},
                    },
                    {
                        .actionKey = "test.scalar",
                        .source = Binding::Value{.control = Action::Standard::Mouse::Wheel, .sourceComponent = 0},
                    },
                },
        };
    }
} // namespace GameWIP::Game::Runtime::Settings
