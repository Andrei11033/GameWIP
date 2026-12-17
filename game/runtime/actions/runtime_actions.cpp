/// @file runtime_actions.cpp
/// @brief Runtime-owned action definitions and evaluation.

#include "runtime/actions/runtime_actions.h"

#include <utility>

namespace GameWIP::Game::Runtime
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;

    void RuntimeActions::onExitActivated(void *userData, const Action::Types::StateEvent &) noexcept
    {
        auto *actions = static_cast<RuntimeActions *>(userData);
        if(actions != nullptr)
        {
            actions->exitRequested_ = true;
        }
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::initialize()
    {
        using Result = GameWIP::Status::Types::Result<void>;

        exitRequested_ = false;

        // Base application actions

        Action::MapDefinition definition{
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
            .actions =
                {
                    {
                        .key = "app.exit",
                        .label = "Exit",
                        .kind = Action::Types::ActionKind::Button,
                        .callbacks =
                            {
                                .userData = this,
                                .onActivated = &RuntimeActions::onExitActivated,
                            },
                    },
                },
            .bindings =
                {
                    {
                        .actionKey = "app.exit",
                        .contextKey = "primary",
                        .source =
                            Action::Types::Binding::Chord{
                                .controls = {Action::Standard::Key::Escape},
                                .gesture = Action::Types::Binding::Press{},
                            },
                    },
                },
        };

        // Create the immutable map and its editable default profile

        auto map = Action::Map::create(std::move(definition));
        if(!map.ok())
        {
            return Result::failure(map.status());
        }

        auto profile = map.value().makeDefaultProfile();
        if(!profile.ok())
        {
            return Result::failure(profile.status());
        }

        // Create the frame processor

        auto processor = Action::Processor::create(map.value(), std::move(profile).value());
        if(!processor.ok())
        {
            return Result::failure(processor.status());
        }

        processor_ = std::move(processor).value();
        return Result::success();
    }

    GameWIP::Status::Types::Result<void> RuntimeActions::update(
        const Input::Types::Frame &frame,
        std::span<const Input::Types::DeviceInfo> devices,
        Action::Types::Seconds elapsed)
    {
        return processor_.update(frame, devices, elapsed);
    }
} // namespace GameWIP::Game::Runtime
