@page action_troubleshooting Troubleshooting

## An Action does not activate

- Confirm the action key exists in the `Map` and its context is active.
- Check the profile binding status and ensure its device and control selectors
  resolve to connected Input descriptors.
- Confirm the captured frame contains the expected event or current state. Held
  absolute-state recovery requires Input to capture the matching state channel.
- When using `Processor::update(..., scope)`, verify the event surface matches
  `scope.surface`, or that a device-wide event is allowed by
  `scope.includeDeviceWide`.

## A Tool activates gameplay actions

Use separate Action processors for the Main and Tool. Give each processor the
same captured frame with its own `UpdateScope`; Main receives the Main surface,
and the Tool receives its surface. The Tool excludes device-wide input by
default when opened through WindowManager. Do not feed an unscoped update to a
processor that must ignore other windows.

## Focus changes leave an action held

Input invalidates held window-bound controls for the surface that loses focus.
Keep the focused window attached to the same shared Input session and continue
calling the scoped processor update so it consumes the invalidation event. A
surface ID belongs to one attachment lifetime and should not be persisted in a
profile.

## Profile edits do not affect a processor

The processor evaluates its current profile. Apply the edited profile through
`Processor::applyProfile()` on the same serialized call stream, or update it
through WindowManager's `withActionProcessor()` callback. Do not update or edit
one Processor concurrently from multiple threads.

## A callback runs on an unexpected thread

Standalone Action invokes callbacks synchronously on the thread calling
`Processor::update()`. WindowManager invokes Action callbacks on the processor's
Shared or Dedicated worker. Callbacks that interact with game-thread state
should post commands or synchronize their shared state. A WindowManager API
call from any of its callbacks returns `ResourceBusy`.

For Input attachment and Windows Raw Input diagnostics, see @ref
input_window_surfaces and @ref window_manager_input_routing.
