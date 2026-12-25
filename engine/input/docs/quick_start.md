@page input_quick_start Quick start

Input separates its portable, frame-based API from the optional Desktop
attachment that supplies window-bound observations. A `System` owns one capture
session; attach after opening the system and detach before closing it.

## Include and link

```cpp
#include "input/input.h"
#include "input/desktop/attachment.h"
```

Link Desktop-window consumers to `GameWIP::InputDesktop`. It links `Input` and
`Desktop` and provides the same attachment API on each platform where the
adapter is implemented. Consumers that only need the portable Input API can
continue to link `GameWIP::Input` alone.

## Attach to a Desktop Window

Open the Window and Input system, then attach them. Opening `System` starts the
selected window-independent providers; Desktop message pumping routes
window-bound input to the attachment automatically. The complete lifecycle
example below shows the attach call and cleanup order.

By default, Windows tries each available input backend. Set
`Configuration::enabledBackends` before `System::open()` to select
`Win32RawInput`, `Win32Hid`, `XInput`, `GameInput`, `DirectInput`,
`Win32WindowMessage`, or `Win32PrecisionTouchpad`; an empty list disables them
all. `System::backends()` reports every supported backend, including disabled
and unavailable providers. It also reports XInput, GameInput, and HID before an
attachment exists.
`Attachment::backends()` reports only the window-bound Raw Input, DirectInput,
window-message, and Precision Touchpad backends. Disabled backends are not
initialized or polled. `Win32Hid` is independent of the Raw Input keyboard and
mouse backend; when selected with an attachment, it also uses Raw Input reports
as a fallback for HID interfaces Windows will not open directly.

The optional `Win32PrecisionTouchpad` backend receives the two-finger gesture
pointer messages Windows exposes to touchpad-capable windows. It reports the
contacts and positions in those messages and leaves them unhandled so Desktop
can continue its normal message processing. Use the HID backend when you need
raw touchpad reports, including single-finger contact data.

The window-message backend supplies a keyboard fallback without physical-device
identity. Keys outside the standard vocabulary retain their HID keyboard usage
identity when Windows provides a scan-code mapping. Raw Input preserves
physical-device identity for keyboard and mouse reports.

## Capture and detach

Keep the `System`, `Attachment`, and `Frame` in stable storage. The Window and
System must outlive the attachment. Open, attach, Desktop event pumping, capture,
and detach must run on their shared owner thread:

```cpp
#include "desktop/window.h"
#include "input/desktop/attachment.h"

GameWIP::Desktop::Window window;
if(!window.open().ok())
{
    return 1;
}

GameWIP::Input::System input;
GameWIP::Input::Types::Configuration inputConfiguration{};
inputConfiguration.captureControlStates = true;
if(!input.open(inputConfiguration).ok())
{
    static_cast<void>(window.close());
    return 2;
}

GameWIP::Input::Attachment attachment;
if(!attachment.attach(input, window).ok())
{
    static_cast<void>(input.close());
    static_cast<void>(window.close());
    return 3;
}

// ... capture loop ...

if(!attachment.detach().ok())
{
    // Log or handle detach failure
}
static_cast<void>(input.close());
static_cast<void>(window.close());
```

The Desktop attachment forwards window messages internally. Capture once per
iteration of the application's event or frame loop. Attach every window that
should publish keyboard, pointer, or text input to the same attachment and
Input session; each attached window receives a distinct runtime `SurfaceId`.

## Resolve and read controls

Query full device descriptors when you need names, source lists, control
descriptors, or element IDs. The frame also has a compact device snapshot and a
lazy category-filtered view:

```cpp
const auto devicesResult = input.devices();
if(!devicesResult.ok())
{
    return 4;
}
const std::span<const GameWIP::Input::Types::DeviceInfo> devices = devicesResult.value();
for(const GameWIP::Input::Types::DeviceInfo &device : devices)
{
    // Inspect complete descriptors when needed.
}
```

Capture into a reusable frame in the application loop, then query its state.
`Frame::events()` and the compact device inventory are available by
default. Current aggregate control snapshots are opt-in; enable
`Configuration::captureControlStates` before opening the system when you need
held-state queries such as `Frame::isDown()` or numeric `ControlState` values.
Aggregate press and release queries work from logical events without that
snapshot:

```cpp
GameWIP::Input::Types::Frame frame;
while(appIsRunning)
{
    // Pump Desktop events; the attachment receives its window messages.
    const auto capture = input.capture(frame);
    if(!capture.ok())
    {
        break;
    }

    if(frame.isDown(GameWIP::Input::Standard::Key::W))
    {
        // Move forward.
    }

    for(const GameWIP::Input::Types::DeviceState &device :
        frame.devices(GameWIP::Input::Types::DeviceCategory::GameController))
    {
        // Check device.connected or query its controls below.
    }
}
```

The no-argument `Frame::controlStates()` span contains one logical state per
device and control identity/reporting mode. Use `controlStates(deviceId)` to
inspect one device, or `findControlState(deviceId, identity)` for a direct
lookup. These queries work when source details are disabled. `System::devices()`
remains the place to resolve complete descriptors and retain `ElementId` values.

Logical absolute controls with declared normalization expose normalized values
through `ControlState::value`. A left trigger normalized by its source metadata
can be read like this:

```cpp
const GameWIP::Input::Types::ControlIdentity leftTrigger{
    .standard = GameWIP::Input::Standard::Gamepad::LeftTrigger,
};
if(const GameWIP::Input::Types::ControlState *state = frame.findControlState(gamepadId, leftTrigger);
   state != nullptr && state->validity == GameWIP::Input::Types::ValueValidity::Valid)
{
    if(const double *value = std::get_if<double>(&state->value))
    {
        // A declared unipolar range is presented in [0, 1].
        const double triggerAmount = *value;
    }
}
```

Vectors use `Vector2F64` or `Vector3F64` when all components have a supported
transform. Source descriptors and ranges remain unchanged. Set
`Configuration::captureSourceDetails = true` before opening the system when you
also need the source-scale `Frame::states()` values or each original report in
`Frame::sourceEvents()`. Element and component helpers that use `ElementId` or
`ComponentId` also require this source data. Absolute component deltas use the
source's scale; relative component deltas return the frame's accumulated
reported delta, unchanged by range normalization. This detail capture is opt-in
because it retains and summarizes source observations for the captured
interval.

`Frame::wasChanged` and `changeCount` count observed value changes in retained
events. Identical samples and initial samples without a known baseline do not
count. Numeric relative values accumulate for the frame; a relative Boolean
retains its latest sample so transitions between reports can be observed.
`componentDelta` returns current-minus-prior for absolute values or the
accumulated numeric relative delta; relative values remain in their reported
scale even when their descriptors include a range. It is empty when the
component or baseline is unavailable, or the difference is not representable.
A discontinuous frame may be incomplete; `events()` exposes its retained
reports.

Controls outside the standard vocabulary can be queried with their canonical
identity. For example, HID keyboard usage `0x07:0x6D` is F18:

```cpp
const GameWIP::Input::Types::ControlIdentity f18{
    .hid = GameWIP::Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x6D},
};
if(frame.wasPressed(device, f18))
{
    // The logical device's F18 control became active.
}
```

This query and `Frame::events()` aggregate matching absolute Boolean controls
across grouped backend sources. Identified numeric controls also publish one
logical event using the backend with the highest declared value priority;
registration order breaks ties. Relative deltas come only from the selected
source. Matching uses control identity, not backend kind or display labels;
controls without a shared identity remain source-specific.

`appIsRunning` represents the application's existing loop condition. Query
helpers search connected devices by default and return the first match; pass a
device ID to restrict the search. Selectors filter lookup results by the
criteria supplied, not the live controls captured by a backend. Controls
outside the standard vocabulary remain available through HID identities or
producer-defined persistent keys. Runtime IDs are valid only for the current
open session.

## Mice and pointer position

Raw Input preserves physical-device identity: each mouse has its own buttons,
wheel, and relative movement elements. Those reports are delivered through
`WM_INPUT`. In contrast, `WM_MOUSEMOVE` reports the shared client-relative
cursor position and does not identify which physical mouse caused it. Input
therefore exposes cursor position as `Standard::Pointer::Position` on a
window-level pointer device, separate from the per-device mouse controls.

## Synthetic observations

Include `input/synthetic.h` for deterministic tests or explicit software input.
Attach a `Synthetic::Source` before publishing values or text, and detach it
before its `System` closes. `Source::setAbsoluteValue` replaces an absolute
value, while `Source::addRelativeDelta` adds a delta for the current frame.
`Source::setValue` uses the reporting mode in the element descriptor.
Synthetic devices default to model-level identity; set
`SyntheticDeviceDescription::identityConfidence` when a test needs to model a
stronger device identity.
Use `Source::findElement(device, persistentKey)` to retrieve an owned runtime
element ID for value injection when a decoder has hidden that native element
from the public device descriptor. Tests can call `Source::markDiscontinuity()`
to mark the next captured frame as potentially incomplete and verify how
consumers recover from source loss.

For text, use `attachment.surfaceId(window)` to find the runtime surface for a
specific attached Desktop window. Window-bound events and frame state carry
that surface. Device-wide input, such as controller reports, has an invalid
surface. Focus loss and surface detach invalidate held controls only for the
affected window. Surface IDs live only for the current attachment and should
not be written to user settings.

```cpp
const auto surface = attachment.surfaceId(window);
if(surface.isValid())
{
    static_cast<void>(source.commitText(surface, "Hello"));
}
```
