@page input_troubleshooting Troubleshooting

## No window keyboard or pointer events

- Open the `Input::System` before attaching a Desktop window.
- Attach each window to the same `Input::Attachment` and keep attachment,
  capture, and Desktop message pumping on their shared owner thread.
- Inspect `System::backends()` and `Attachment::backends()` for disabled,
  unavailable, or failed window providers.
- Verify the window is open and receives the relevant native messages.

Window-bound providers start through `Input::Attachment`; opening the portable
Input system alone does not attach it to a Desktop window.

## An event has the wrong surface

Use the surface returned by `Attachment::attach()` for that window and query a
window's current identity with `surfaceId(window)`. Surfaces are transient and
are not interchangeable with Desktop `WindowId` values. A window that has lost
focus should stop producing ordinary keyboard and pointer input.

## A held control survives focus loss

Keep polling Desktop and capturing Input after focus changes. Input invalidates
the held window-bound values for the surface that loses focus. If a surface is
detached, detach it while the window and Input session are still open so its
held state can be invalidated before the message sink is removed.

## Raw Input is missing or overwritten on Windows

Raw Input registration is process-wide and permits one target per device
class. Input registers without a fixed target and does not request background
input, so the focused application window receives foreground Raw Input. Another
library in the process can replace the registration. Keep Raw Input ownership
in one shared attachment and inspect attachment backend status after setup.

## No controller events

Controllers are device-wide and do not need a Desktop surface. Confirm a
controller backend is selected in `Types::Configuration`, then inspect
`System::backends()` for its availability and startup status. A scoped Action
processor also needs `UpdateScope::includeDeviceWide` enabled to receive those
events.

See @ref input_window_surfaces for attachment lifetime and routing details.
