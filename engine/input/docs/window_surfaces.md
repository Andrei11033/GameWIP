@page input_window_surfaces Multiple Desktop window surfaces

One `Input::System` and one `Input::Attachment` can serve multiple Desktop
windows. Attach each open window to the same attachment on the shared owner
thread:

```cpp
GameWIP::Input::Attachment attachment;
const auto mainSurface = attachment.attach(input, mainWindow);
const auto toolSurface = attachment.attach(input, toolWindow);
if(!mainSurface.ok() || !toolSurface.ok())
{
    return 1;
}
```

Each successful attachment returns a nonzero `Input::Types::SurfaceId`. Query
it later with `attachment.surfaceId(window)`, and remove one window with
`attachment.detach(surface)`. The Window and Input system must remain alive
until the corresponding surface is detached. All windows and Input operations
share the attachment owner thread.

## Surface attribution

Every window message is forwarded with the surface for the window that received
it. `Input::Types::Event::surface`, `ElementState::surface`, and
`ControlState::surface` identify the last observation's surface. Device
connection and device-wide reports have an invalid surface. `TextEvent` remains
a content payload; its enclosing `Event` carries the surface.

Input does not choose gameplay policy. An Action processor can accept one
surface and optionally accept device-wide events with
`Action::Types::UpdateScope`. This lets a game processor read the Main window
and controllers while a separate tool processor reads only its own window.
Surface IDs are created at runtime and do not belong in saved profiles.

When a window loses focus, Input invalidates held window-bound controls for
that surface. Detaching a surface also invalidates its held state before
removing the Desktop message sink. Other surfaces remain attached. If the
native provider anchor window is detached while other surfaces remain, the
Win32 adapter rebinds window-owned providers to a remaining window; this may
publish device disconnect and reconnect transitions.

## Windows Raw Input

Raw Input registrations are process-wide and permit one registration target per
device class. Input registers without a fixed `HWND` target so foreground
Raw Input reaches the focused application window and can be attributed to that
window's surface. The registration does not request background input. Another
library in the same process can replace the registration, so applications
should keep Raw Input ownership in one shared Input session.

The other selected Win32 providers still use their native attachment lifecycle.
`Input::Attachment` keeps one active provider anchor and moves it when that
window is detached. DirectInput, HID device notifications, and Precision
Touchpad are still governed by the selected backend's capabilities and
availability. The optional Precision Touchpad backend registers its current
provider anchor as the touchpad-capable window, so enhanced touchpad pointer
reports follow that anchor; ordinary mouse and keyboard messages remain
surface-aware on every attached window. When the anchor is detached, the
adapter rebinds that registration to a remaining window. Inspect
`Attachment::backends()` and `System::backends()` for backend status.

## Related pages

- @ref input_quick_start
- @ref action_library
- @ref window_manager_library
