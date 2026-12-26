@page window_manager_threading Threading and lifetime

WindowManager uses one owner worker for all managed Desktop windows and the
shared Input session. It does not create one thread per window. The owner worker
is started lazily and serializes open, Desktop polling, Input capture, queries,
and close. Public Manager calls are synchronous and serialized.

Use one Manager for the application. Win32 Input attachment ownership is
process-wide; creating a second Manager can still create Desktop windows, but
its requested Input attachment can fail with `ResourceBusy` while another
attachment is active.

## Action worker modes

`Types::Settings::actionWorker` defaults to `Types::ActionWorkerMode::Shared`. One shared
worker updates every processor assigned to it, reducing thread and stack
memory. A `Types::ActionSettings::worker` override can select `Dedicated`; each such
processor receives one worker and independent processors update concurrently.
Workers start only when their Action processor is created.

`update(elapsed)` captures one frame and submits it once to each active worker
group. It waits for the full group barrier before returning. Frames cannot
overlap or arrive out of order. Shared processors run serially on their group;
Dedicated groups run in parallel. Use Dedicated only when processor work is
large enough to justify the extra thread and memory.

When an Input capture or device query fails, `update()` succeeds with
`UpdateResult::inputFailure`, marks `inputCaptured` and
`actionProcessorsUpdated` false, and skips Action for that call. Manager adds
that call's elapsed time to the next Action update. Other Desktop, close, or
Action worker failures are returned as failed `Result` values. If no Input
system is open, Manager can still run Action with the current empty frame.

## Callback threads

- `withWindow()` and `withInput()` callbacks run on the owner worker.
- Action callbacks and `withActionProcessor()` callbacks run on the processor's
  Shared or Dedicated worker.
- Separate Dedicated callbacks may run concurrently.
- Manager calls made from a callback return `ResourceBusy`.
- Callback arguments are borrowed for the callback duration. Do not store
  references or pointers to a Window, Input frame, device span, Action processor,
  or `Types::ActionContext`.
- `Settings::inputSetup` runs on the owner worker before each fresh Input open.
  Its context is borrowed and must outlive Manager.
- Manager and every callback context must outlive all callbacks. Do not destroy
  Manager from a callback.

Action callbacks should update thread-safe state or post commands to the game
thread. Do not assume a callback runs on the thread calling `Manager::update()`.
Action callbacks must follow Action's no-throw callback contract.

## Lifetime and failure

The Manager owns each `Desktop::Window`, the Input system and attachment, and
managed Action processors. A `WindowId` and `SurfaceId` identify only the
current open lifetime. Close windows through Manager so Input surfaces detach
before their borrowed Desktop windows are destroyed.

Call `close()` or `closeAll()` while the Manager is alive when cleanup status
matters. The destructor joins workers and attempts cleanup but cannot return a
failure status. Desktop and Input operations are owner-thread-affine; do not
destroy or close a borrowed resource from a callback.

## Runtime cost

The Manager thread is shared by all windows. Input captures once per update and
reuses its frame storage. Action receives borrowed spans and one frame rather
than a copy per processor. Shared worker mode uses the fewest Action threads;
Dedicated adds one native thread per active processor and allows parallel work.
