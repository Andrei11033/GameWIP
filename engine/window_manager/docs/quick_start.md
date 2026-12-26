@page window_manager_quick_start Quick start

WindowManager opens windows and connects Action to frames captured from one
shared Input session. Keep simulation timing in the application and call
`update()` once for each frame or event cycle.

## Define one Action map

```cpp
#include "action/action.h"
#include "desktop/window.h"
#include "window_manager/window_manager.h"

namespace Action = GameWIP::Action;
namespace Desktop = GameWIP::Desktop;
namespace WindowManager = GameWIP::WindowManager;

Action::MapDefinition definition{
    .contexts = {{.key = "gameplay", .activeByDefault = true}},
    .actions = {
        {.key = "player.jump", .kind = Action::Types::ActionKind::Button, .contexts = {"gameplay"}},
    },
};

auto mapResult = Action::Map::create(std::move(definition));
if(!mapResult.ok())
{
    return 1;
}
```

## Open Main and an optional Tool

On Windows, attach Desktop's application manifest requirements to the game
executable as described in @ref window_manager_package.

The profile is omitted below, so each processor starts with the map's default
profile. The Tool receives its own processor and reads only its own window
surface by default.

```cpp
WindowManager::Manager manager;

Desktop::Types::Description mainDescription{};
mainDescription.windowed.clientSize = {.width = 1600, .height = 900};
const auto main = manager.openMain(mainDescription, WindowManager::Types::ActionSettings{.map = mapResult.value()});
if(!main.ok())
{
    return 2;
}

const auto tool = manager.openTool(
    {},
    WindowManager::Types::ActionSettings{.map = mapResult.value()});
if(!tool.ok())
{
    return 3;
}

const auto updateStatus = manager.update(Action::Types::Seconds{1.0F / 60.0F});
if(!updateStatus.ok())
{
    return 4;
}
if(updateStatus.value().inputFailure.has_value())
{
    // Report the recoverable failure; Manager carries elapsed time forward.
}
```

Window creation failure is returned by `Result`. Input and Action startup
failures leave the native window open and are reported in `Types::OpenResult` as
`inputFailure` and `actionFailure`. Inspect `inputBackends()` and
`inputHealth()` for session state. Each successful `update()` returns an
`UpdateResult`; `actionProcessorsUpdated` is true only when at least one managed
processor consumed the frame. Only inspect `withInput()` as a fresh frame when
`inputCaptured` is true. When `inputFailure` is set, Action processors are
skipped for that call and receive the accumulated elapsed time on the next
successful Action update.

## Read managed Action state

Borrow the processor on its worker. Do not retain it or the context after the
callback. Manager performs every update and waits for all Action workers before
returning from `update()`. A processor-bound helper such as
`Action::BindingSession` must also stay within one callback. Use
`Action::BindingCapture` for capture that spans multiple updates, then bind its
result inside a later callback.

```cpp
const auto jump = mapResult.value().findAction("player.jump");
if(jump.has_value())
{
    static_cast<void>(manager.withActionProcessor(main.value().window, [&](Action::Processor &processor,
                                                                          const WindowManager::Types::ActionContext &context)
                                                   {
                                                       const Action::Types::ActionState *state = processor.state(*jump);
                                                       if(state != nullptr && state->active)
                                                       {
                                                           // Post a command to the simulation thread.
                                                       }
                                                       static_cast<void>(context.frame.sequence());
                                                   }));
}
```

Use `withInput()` when a window has Input but no Action processor or when code
needs the latest shared frame directly. It runs on the Desktop/Input owner
thread and provides a const Input system view, frame, and device descriptors.

## Add a display extension

An extension requires an open Main window. It opens borderless fullscreen on
the selected monitor, has no native owner, and receives no Input. The
application associates it with its rendering setup through `WindowId` and
`withWindow()`.

```cpp
const auto extension = manager.openExtension(monitorId);
if(!extension.ok())
{
    return 5;
}
```

See @ref window_manager_input_routing for surface rules and @ref
window_manager_threading for callback and worker-thread constraints.
