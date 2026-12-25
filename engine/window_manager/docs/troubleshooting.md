@page window_manager_troubleshooting Troubleshooting

## The window opened but Input or Action did not

`open()` returns success when Desktop created the window. Check
`Types::OpenResult::inputFailure` and `Types::OpenResult::actionFailure` for requested
subsystem failures. `Input::Attachment` is provided by the optional
`GameWIP::InputDesktop` package; on platforms without it, attached-window
Input reports `Unsupported`. `inputBackends()` reports backend-specific
availability and failure details after Input starts.

An Action processor can start while Input attachment fails. Its update scope
still filters input; inspect both failure fields before assuming it can receive
surface events.

## A Tool triggers gameplay

Check that Main and Tool have different runtime surfaces and that Action
processors use the intended `UpdateScope`. WindowManager assigns Tool its own
surface and excludes device-wide events by default. Calls to
`setDeviceWideInput(toolId, true)` deliberately allow controllers and other
unscoped events into that processor. Device-wide input can also reach Main
while a Tool is focused by design.

## A held key remains active after focus moves

Input invalidates controls for a surface on focus loss and detach. Make sure
Desktop events are pumped through `Manager::update()` and that the window was
attached to the shared Input session. Action scope changes also reset processor
runtime state before processing a new scope.

## Raw Input is missing

Raw Input registration is process-wide. Another library can replace Input's
registration, and only the foreground application window receives the default
Raw Input stream. Check the `Win32RawInput` status in `inputBackends()` and
keep one Input attachment as the process owner.

## Manager callback returns ResourceBusy

Manager callbacks run on a worker that Manager methods would need to synchronously
wait for. A Manager call from `withWindow()`, `withInput()`, Action callbacks,
or `withActionProcessor()` returns `ResourceBusy` to avoid self-deadlock. Store
the requested change and apply it after the callback returns.

## Close reports a cleanup error

The failed resource remains managed when cleanup needs a retry. Call
`close(id)` or `closeAll()` again and inspect the returned Status. The Manager
destructor can only make a best-effort attempt; explicitly close while the
status is still observable.
