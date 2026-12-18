/// @file action_map.cpp
/// @brief Defines the runtime's application actions and shortcuts.

#include "runtime/actions/settings/action_map.h"

namespace GameWIP::Game::Runtime::Settings
{
    namespace Action = GameWIP::Action;
    using ActionKind = Action::Types::ActionKind;
    namespace Binding = Action::Types::Binding;

    Action::MapDefinition actionMap(const ActionMapCallbacks &callbacks)
    {
        return {
            // The runtime has one active context for its application shortcuts.
            .contexts =
                {
                    {
                        .key = "primary",
                        .label = "Primary",
                        .priority = 0,
                        .mode = Action::Types::ContextMode::Overlay,
                        .activeByDefault = true,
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
                },

            // Escape exits; Enter reports the current profile.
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
                },
        };
    }
} // namespace GameWIP::Game::Runtime::Settings
