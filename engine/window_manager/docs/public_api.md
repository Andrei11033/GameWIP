@page window_manager_public_api Public API

Include `window_manager/window_manager.h` and link `GameWIP::WindowManager`.
The header includes the public Desktop, Input, Action, and Status types used by
its API.

## Manager construction

`WindowManager::Manager` is noncopyable and nonmovable. Construct it with
`Types::Settings{}` or provide `Types::Settings` to choose shared Input
configuration and the default Action worker mode. `Settings::inputSetup` can
register decoders or configure the closed `Input::System` before each fresh
open; its borrowed context must outlive Manager. Worker threads start lazily on
the first Manager operation that needs them.

## Open methods

| Method | Arguments | Behavior |
| --- | --- | --- |
| `open(role, description, action, input, close)` | `Types::WindowRole`, `Desktop::Types::Description`, optional `Types::ActionSettings`, `Types::InputAttachmentPolicy`, `Types::ClosePolicy` | Generic Main or Auxiliary open. `Automatic` attaches Main and windows with Action settings; `Attach` always attaches; `None` skips window-bound attachment. |
| `openMain(description, action, close)` | Desktop description, optional Action settings, and close policy | Opens the only Main and attaches shared Input. |
| `openExtension(monitor, description, close)` | Monitor ID, Desktop description, and close policy | Opens an Auxiliary borderless fullscreen display extension. |
| `openTool(description, action, close)` | Desktop description, optional Action settings, close policy | Opens an input-enabled Auxiliary. A Main owner is used by default when Main already exists. |
| `openDebug(description, close)` | Desktop description and close policy | Opens a nonfocusable Auxiliary display window without Input or Action. Main is the native owner by default when Main already exists. |

Every open method accepts a `Desktop::Types::Description` directly. There is
no second geometry or Desktop settings type. The preset helpers set common
visibility, focus, fullscreen, ownership, and subsystem defaults. Use generic
`open()` for a different role policy or call Desktop methods through
`withWindow()` after opening.

`Types::OpenResult` contains the new `WindowId`, Main/Auxiliary role, optional
runtime Input surface, optional Input and Action failure statuses, and the
backend status snapshot. A native window is created before Input and Action
setup, so a failure in either subsystem does not discard the usable window.

## Update, close, and queries

`update(elapsed)` requires finite, nonnegative elapsed time. It pumps Desktop
once, applies close requests, captures Input once when open, and waits for all
Action processors to consume that frame. Its successful result reports Desktop
queue drops, whether a fresh Input frame was captured, and whether any managed
Action processor consumed the frame. An Input capture or device-query failure is
recoverable and appears as `inputFailure`; that call does not update Action,
and its elapsed time is included in the next successful Action update. Desktop
pump, close handling, and Action worker failures remain failed `Result` values.

`close(id)` closes an Auxiliary by itself. Closing Main closes all managed
windows. `closeAll()` closes every window and the shared Input session.
`requestClose(id)` queues a close intent for Manager policy to process during
the next update. `takeCloseRequests()` drains all native close intents,
including RoleDefault requests that Manager already handled and windows that
are now closed. A Main close request is reported before Manager closes the
whole group. `dismissCloseRequest(id)` clears a Manual window's native sticky
request so another one can be reported. Explicit `close(id)` calls do not
create close notifications.

`mainWindow()`, `focusedWindow()`, `windows()`, and `isOpen()` return snapshots.
`inputBackends()` and `inputHealth()` inspect the shared Input session.
`setDeviceWideInput(id, enabled)` changes device-wide inclusion for one Action
processor.

## Borrowed callbacks

`withWindow(id, callback)` runs on the Desktop owner thread and gives a borrowed
`Desktop::Window&`. Use this for advanced native window properties or event
queues. The callback must not retain the reference or call Manager methods.

`withInput(callback)` runs on the same thread and gives a `Types::InputContext`
with the const shared `Input::System`, latest `Frame`, device descriptors, and
last elapsed time. Manager remains responsible for capture and close.

`withActionProcessor(id, callback)` runs on that processor's Action worker and
gives an `Action::Processor&` plus `Types::ActionContext` with the latest frame,
device descriptors, scope, and elapsed time. Use it for profile, binding,
context, and state APIs. Do not call `Processor::update()`; Manager owns that
ordering. Callback arguments are valid only until the callback returns.
Processor-bound helpers such as `Action::BindingSession` must also end within
the callback. For capture that spans updates, keep an `Action::BindingCapture`
outside and advance it and bind its result inside each callback.

Manager methods called from any Manager callback return `ResourceBusy`; this
prevents a synchronous cross-thread call from waiting on the worker that is
currently running the callback. Callbacks return `void`; capture results by
reference and keep those references alive through the synchronous call.
Manager must outlive callback contexts and must not be destroyed from one of
its callbacks.

## Status behavior

- Invalid roles or enum values return `InvalidArgument`.
- A second Main returns `AlreadyExists`.
- Extension open without Main returns `NotOpen`.
- Unknown window IDs return `NotFound`.
- Input or Action setup failures are reported in `Types::OpenResult`; window creation
  failures are returned as failed `Result` values.
- Desktop or Input cleanup failures are returned from explicit close calls.
  Destruction performs best-effort cleanup, so call `closeAll()` first when the
  result must be inspected.

See @ref GameWIP::WindowManager::Manager for exact declarations and field
documentation.
