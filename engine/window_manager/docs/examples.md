@page window_manager_examples Examples

## Generic auxiliary window

Pass the Desktop description directly and choose whether it joins shared Input:

```cpp
GameWIP::Desktop::Types::Description description{};
description.windowed.clientSize = {.width = 900, .height = 700};

const auto inspector = manager.open(
    GameWIP::WindowManager::Types::WindowRole::Auxiliary,
    description,
    std::nullopt,
    GameWIP::WindowManager::Types::InputAttachmentPolicy::Attach);
```

The generic open leaves the description as supplied. Its role gives it the
Auxiliary close behavior. Add `Types::ActionSettings` to create a processor
that reads only this surface.

## Tool and Debug presets

`openTool(description, action)` attaches Input and optionally creates a
processor. Main is its native owner by default when it already exists, so the
window is grouped with Main for ordinary native ownership behavior. Pass an
explicit `description.owner`, or use generic `open()`, for a different owner
policy.

`openDebug(description)` creates a visible, nonfocusable Auxiliary without
Input or Action. The default Desktop controls include Close. Its client area
does not pass pointer input through to another window. Main is the native owner
by default when present.

## Multimonitor extension

```cpp
const auto extension = manager.openExtension(monitorId);
if(extension.ok())
{
    // Associate extension.value().window with application rendering state.
}
```

The extension stays borderless fullscreen on the selected monitor. Manager
mirrors Main minimize and restore in `update()`, but does not copy Main's
maximize state. Close it independently with `manager.close(extensionId)`.

## Manual close policy

Use Manual when the application must decide whether to accept a native close
request:

```cpp
const auto tool = manager.openTool({}, std::nullopt, GameWIP::WindowManager::Types::ClosePolicy::Manual);
if(tool.ok())
{
    static_cast<void>(manager.update(elapsed));
    const auto requests = manager.takeCloseRequests();
    if(requests.ok() && !requests.value().empty())
    {
        // Ask the application whether to close this window.
        static_cast<void>(manager.close(requests.value().front().window));
    }
}
```

If the application keeps the window open, call `dismissCloseRequest(id)` to
clear its sticky Desktop request before another native close can be reported.

## Advanced Desktop access

```cpp
static_cast<void>(manager.withWindow(windowId, [](GameWIP::Desktop::Window &window)
                                     {
                                         static_cast<void>(window.setAlwaysOnTop(true));
                                         GameWIP::Desktop::Types::Event event{};
                                         while(window.popEvent(event))
                                         {
                                             // Keep application-specific handling here.
                                         }
                                     }));
```

Manager pumps Desktop but does not drain a window's queue. The callback runs on
the owner worker and must not call Manager methods or retain the Window
reference.
