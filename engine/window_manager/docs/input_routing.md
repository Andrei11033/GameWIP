@page window_manager_input_routing Input routing

WindowManager owns one `Input::System` and one `Input::Attachment` for all
input-enabled windows. Each attached Desktop window receives its own transient
`Input::Types::SurfaceId`. Input events and current element/control states
carry the surface that produced the latest observation. Controller and other
device-wide events have an invalid surface.

## Main and Tool scopes

Every managed Action processor gets a runtime `Action::Types::UpdateScope`:

| Processor | Surface | Device-wide input |
| --- | --- | --- |
| Main | Main window | Included by default |
| Tool | That Tool window | Excluded by default |
| Generic Auxiliary | Its attached surface, if one exists | Excluded by default |

The Main processor continues to receive controller input while a Tool is
focused. Keyboard, mouse, and text events from the Tool are tagged with its
surface and filtered from Main. Tool Action uses a separate processor and
cannot activate Main bindings from its window input. Change a processor's
controller policy with `setDeviceWideInput()`.

An extension is a display window, not a second game-input surface. It has no
Input attachment or Action processor; Main remains the game input surface for
the combined display.

Focus loss invalidates held controls for only the surface that lost focus.
Detaching a surface also invalidates its held controls before removing its
message sink. This lets a different window keep its state and Input session.

## Win32 Raw Input

Raw Input registrations are process-wide and allow one target per device class.
Input registers without a fixed `HWND` target, so Raw Input is delivered to the
foreground application window and tagged by the surface of that window's
message stream. The registration does not request background input. Other
code in the process can replace the registration; use one shared Input
attachment as the application's owner.

The Win32 Input adapter rebinds its native provider anchor if that particular
window is detached while other input surfaces remain. Provider detach/attach
can generate device lifecycle events and descriptor revisions. Backend status
remains available from `inputBackends()`.

The optional Precision Touchpad backend currently registers that single
provider anchor as its touchpad-capable window. Enhanced touchpad reports follow
the anchor; regular mouse and keyboard events remain routed by surface on every
attached window.

`Input::Attachment` can still be used without WindowManager. Its attach,
detach, capture, and Desktop message-pump calls must share their owner thread.
See @ref input_window_surfaces and @ref GameWIP::Action::Types::UpdateScope.
