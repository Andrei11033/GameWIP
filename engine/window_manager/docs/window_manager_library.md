@page window_manager_library WindowManager

`GameWIP::WindowManager` coordinates Desktop windows, one shared Input session,
and the Action processors associated with selected windows. It gives the
application one place to open common window types, pump Desktop, capture Input,
apply Action scopes, and handle close requests.

WindowManager owns window and Input lifetimes. Desktop still owns native window
behavior and event queues; Input owns device discovery and frame capture;
Action owns maps, profiles, and action evaluation. WindowManager passes those
components together without replacing their APIs.

Use one `Manager` for the application. On Windows, Input's native attachment
and Raw Input registration are process-wide, so a second Manager cannot own a
competing Input attachment at the same time.

## Consumer manual

- @subpage window_manager_quick_start - Open a Main window and optional Tool
  processors.
- @subpage window_manager_public_api - Open methods, result types, close
  policy, and borrowed access.
- @subpage window_manager_input_routing - Surface attribution, Action scope,
  and Windows Raw Input behavior.
- @subpage window_manager_threading - Owner threads, Action workers, callback
  lifetime, and performance.
- @subpage window_manager_examples - Main, extension, Tool, Debug, and manual
  close patterns.
- @subpage window_manager_testing - Automated checks and visible manual
  validation.
- @subpage window_manager_troubleshooting - Startup and lifecycle failures.
- @subpage window_manager_package - Installed target and dependency boundary.
- @subpage window_manager_test_hooks - Source-tree-only validation hooks.

## Window roles and presets

`Types::WindowRole` contains only `Main` and `Auxiliary`. A Manager permits one
Main window. Every additional window is Auxiliary, including windows opened by
the presets:

| Method | Desktop defaults | Input and Action | Close and group behavior |
| --- | --- | --- | --- |
| `openMain()` | Visible, focusable, requests focus | Attaches to shared Input; optional Action processor | Main close request closes every managed window; accepts a close-policy override |
| `openExtension(monitor)` | Borderless fullscreen on the monitor, visible, nonfocusable, no native owner | No Input or Action | Auxiliary close; accepts a close-policy override; mirrors Main minimize and restore, stays fullscreen |
| `openTool()` | Visible, focusable, does not request activation; Main is the native owner when one exists | Attaches to shared Input; optional independent Action processor | Auxiliary close; a tool map creates its own processor |
| `openDebug()` | Visible, nonfocusable, does not request activation; Main is the native owner when one exists | No Input or Action | Auxiliary close; standard Desktop close controls remain available |

The presets set common behavior. Pass `Desktop::Types::Description` directly
for geometry and native settings; use generic `open()` when the preset's role
policy is not appropriate. `withWindow()` exposes advanced Desktop controls on
the owner thread.

## Update flow

`Manager::update(elapsed)` pumps Desktop once, applies pending close policy,
mirrors Main minimize and restore to extensions, captures one Input frame when
Input is open, then updates every managed Action processor. Every processor
receives the same ordered frame. The default Shared Action worker updates its
processors serially; Dedicated processors run in parallel. `update()` waits
until all processors have finished, so their states are current on return.

When capture or device discovery fails, `update()` returns a successful
`Types::UpdateResult` containing `inputFailure`, with Input and Action marked
not updated for that call. Manager retries on later calls and carries elapsed
time into the next successful Action update. A missing Input system is distinct
from a failed capture: Action can still update against the empty frame.

`takeCloseRequests()` includes native close intent after automatic RoleDefault
handling as well as Manual requests. A Main close request is queued before
Manager closes the entire group, so the caller can observe it after `update()`.

Main Action uses the Main surface and includes device-wide input by default.
Tool Action uses its own surface and excludes device-wide input by default.
`setDeviceWideInput()` changes this policy for one processor. These rules
prevent keyboard or pointer events from a tool surface from activating game
bindings while keeping controller input available to the Main processor.

## Ownership boundaries

- Desktop owns native window rules and each window's event queue. WindowManager
  pumps events but leaves each queue available through `withWindow()`.
- Input owns backend selection, device descriptions, and frame data. One
  shared session and attachment serve every input-enabled managed window.
- Action owns binding maps, portable profile data, contexts, and action state.
  WindowManager alone updates its managed processors.
- The application owns renderers and simulation timing. A future renderer
  integration can record window-to-renderer associations without taking over
  renderer lifetime.

See @ref GameWIP::WindowManager::Manager for exact declarations and callback
contracts.
