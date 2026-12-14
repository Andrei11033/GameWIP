@page input_decoders Input device decoders

Include `input/decoder.h` to add optional device-specific decoding. The base
Input library does not enable decoders or interpret vendor-specific reports.
Without an added decoder, the normal capture path is unchanged.

The GameWIP build enables available extensions by default. Set
`GAMEWIP_BUILD_INPUT_EXTENSIONS=OFF` to omit them. Extensions that call
`gamewip_register_input_extension` are linked and registered by the GameWIP
runtime. Other extensions remain separate targets and are enabled only when an
application links them and calls their `addTo` function. For example, an
application using Input directly can link `GameWIP::InputDualSense` and register
it before opening the system:

```cpp
#include "input/extensions/dualsense/decoder.h"
#include "input/system.h"

GameWIP::Input::System input;
const auto added = GameWIP::Input::Extensions::DualSense::addTo(input);
if(!added.ok())
{
    return;
}

if(!input.open().ok())
{
    return;
}
```

`addTo` owns the decoder ID and options. The extension decodes DualSense sensor
and touchpad data without changing Input's generic device handling. Input
remains device agnostic. Extensions stay separate from the base Input target.

The DualSense decoder recognizes Sony `054C:0CE6` and `054C:0DF2` controllers.
After a valid full state report, it publishes the gamepad controls and suppresses
the matching native controls to avoid duplicates. Standard gamepad controls use
`Standard::Gamepad` identities; the Edge adds its paddles and function buttons.
The report's D-pad hat code is decoded into the four directional buttons and is
not exposed as a separate control.

It also reports acceleration in m/s², angular velocity in rad/s, two touchpad
contacts with identifiers and pixel coordinates, headset state, and battery
status. Battery percentage is estimated from the controller's 10% capacity
steps. Calibration and pairing Feature reports are used when available;
otherwise the decoder uses nominal sensor scales and keeps unidentified
connections separate. Sources are grouped only when a connected source has
refreshed pairing data; previously identified disconnected sources stay in the
group so reconnects retain the existing logical device. USB and enhanced
Bluetooth state reports are decoded, and Bluetooth sequence gaps mark the frame
discontinuous. Pairing information is read again after reconnect so Bluetooth
enhanced reports are enabled for the new connection; cached identity and
calibration remain available meanwhile.
The sequence counter and device sensor clock remain decoder-internal; opted-in
raw-report capture still includes the original report bytes. Its proposal limit
is higher than the default to accommodate multiple high-rate reports in one
capture.

## Generic HID Digitizer

`InputDigitizer` is a separate optional extension. The GameWIP runtime links
and registers it automatically when Input extensions are enabled. Applications
using Input directly can link `GameWIP::InputDigitizer` and call
`GameWIP::Input::Extensions::Digitizer::addTo` before `System::open`. The
decoder reads the parsed HID Input elements that Input already provides. It
matches standard Digitizer usages, not vendor or product IDs, and does not open
a HID transport or request raw or Feature reports.

Contact fields are associated by their HID collection and component. When a
descriptor reuses one report slot for different contacts, the decoder also
uses the reported Contact Identifier to keep each contact's values separate.
Generic Desktop X and Y are combined as `Contact N Position` only
when the same collection/component also contains a recognized Digitizer
contact field. This keeps ordinary mouse coordinates from being mistaken for
touch positions.
When present, the decoder publishes contact controls for active state,
in-range, quality, touch validity, identifier, position, pressure, barrel
pressure, touch, untouch, tap, data validity, transducer index, battery
strength, invert, secondary tip switch, barrel and secondary barrel switches,
eraser, tablet pick, X/Y tilt, azimuth, altitude, twist, width, and height.

It also publishes report-level values when their corresponding Input usages
are present: contact count and maximum, device mode and identifier, pad type,
latency mode, mechanical force, surface and button switches, and Digitizer
buttons declared with named HID Button usages. Other named scalar
Input usages on the Digitizer page are exposed as source-level controls using
the HID Usage Tables name. This includes device preferences, gesture metadata,
protocol details, and diagnostic values when a backend supplies them as scalar
Input elements.
Collection usages are not treated as values, and unnamed or vendor-defined
scalar usages remain available in their native form. Digitizer Scan Time is
suppressed from public elements and events because it describes report timing,
not a user-facing control. Opted-in raw-report capture can still retain the
original report bytes. Contact identifiers, transducer indices, counts, and
enumerated metadata retain their reported values. Other output
controls preserve the descriptor's component ranges and units, so Input
applies its usual absolute-value normalization.

Some HID touchpads use hybrid reports: the first contact report carries the
number of active contacts, while continuation reports can carry a count of
zero. Contact Count remains report-level metadata; a zero on a continuation
report does not discard the contacts identified by the report stream. The
decoder preserves each identifier and its corresponding contact values across
those reports.

The decoder suppresses native fields when it publishes decoded replacements.
It also suppresses Digitizer Scan Time without publishing a replacement. It
privately receives observations for fields represented by decoded controls,
allowing those controls to continue updating. Unmapped scalar fields stay
available through the normal native HID elements.
Buffered-byte heat-map or gesture payloads and Feature-report-only data are not
decoded by this extension; the HID provider does not expose them as ordinary
scalar Input elements. Applications that need raw report bytes can opt into
Input's raw-report capture separately. The decoder does not consume or hide the
Windows Precision Touchpad gesture stream.

The decoder does not infer a finger, pen, or touch-surface device category from
field usages alone. Backend and decoder metadata remains authoritative. When a
HID source and the Windows Precision Touchpad backend report the same persistent
device identity, Input's normal source grouping can place them on one logical
device; the Digitizer decoder adds contact controls to the HID source while the
OS backend continues to report its own touch and gesture data.
Applications using Input directly opt in explicitly:

```cpp
#include "input/extensions/digitizer/decoder.h"
#include "input/system.h"

GameWIP::Input::System input;
const auto added = GameWIP::Input::Extensions::Digitizer::addTo(input);
if(!added.ok() || !input.open().ok())
{
    return;
}
```

`System` owns each decoder and calls it on the owner thread. It copies the
identifier and rejects duplicates.
`input/decoder.h` is optional and is not included by `input/input.h`.

## Adding an extension

Place each extension in a child directory of `engine/input/extensions` with its
own `CMakeLists.txt`. CMake discovers and builds those targets when Input
extensions are enabled. To make an extension part of the GameWIP runtime's
automatic registration, also register its target and entry point once:

```cmake
gamewip_register_input_extension(
    NAME Example
    TARGET InputExample
    HEADER "input/extensions/example/decoder.h"
    ENTRY_POINT "GameWIP::Input::Extensions::Example::addTo"
)
```

The runtime links the target and calls `addTo` before opening Input. No central
runtime file or option needs updating for each extension.

## Decoder batches

Each callback receives borrowed source and element descriptors, backend value
observations, and raw reports only when `DecoderOptions::rawReports` is enabled.
Parsed HID fields are collected only when `DecoderOptions::parsedHidFields` is
also enabled; it requires `rawReports`. This keeps byte-only decoders from
paying to parse fields they do not use. Borrowed byte and field views remain
valid only for the callback. Descriptor changes discovered during attachment
or hotplug are delivered immediately; value and raw-report batches are
delivered during capture. Input does not call decoders with empty batches.

Raw reports use the bounded capacity configured by Input. They are retained
when either the application requests them in `Configuration` or an enabled
decoder opts in. A decoder receives raw reports only for its own opted-in
callback. `maximumProposals` limits the output from one callback and defaults
to 256. Check each writer result. Exceeding the proposal limit or running out
of memory rejects the entire callback batch.

The Win32 HID provider retains opted-in report bytes even when generic HID
decoding rejects a report. Parsed HID fields are omitted for that report.

Decoders that replace native controls should call `suppressElement` with
`observeValues = true` for each hidden element whose future values they need.
Input then routes those observations only to the decoder that owns that
suppression; they do not enter public events or source-event capture. The
default `observeValues = false` hides the control without retaining future
observations. Other decoders and the application continue to see the normal
frame contract.

Set `DecoderOptions::featureReports` to request Feature reports. Call
`requestFeatureReport(source, reportId)` from any callback, including an
immediate descriptor batch; its completion appears in a later
`DecoderBatchView::featureReports` span. Pending, active, and completed requests
share the decoder's configured count and byte limits. Input opens a source
transport only for an explicit request. Closing the connection waits for an
active native Feature operation to finish.

The DualSense decoder allows the HID transport's full 64 KiB report limit.
Windows exposes the maximum Feature-report size for the entire collection, not
the size for each report ID. Input sizes its reusable transport buffer to the
largest requestable report and each pending buffer to its report size.

## Generic HID binding IDs

`InputHidControls` is an optional decoder extension for applications that want
simple numbered bindings for nonstandard HID controls. The GameWIP runtime
registers it automatically when Input extensions are built. Standalone
consumers can link `GameWIP::InputHidControls` and call
`GameWIP::Input::Extensions::HidControls::addTo` before opening the system.

The extension uses controls with a valid `HidControlId`, regardless of which
backend reports them. Backends can also provide standard identities and
`ControlCategory` flags. Categories can be combined when a control has more
than one useful role. The optional decoder assigns an existing `StandardId` in
the `Generic` domain, such as Button 1, Axis 1, Hat 1, or Sensor 1, to controls
with no existing standard identity. It annotates descriptors only; values and
control transitions are unchanged, and identity updates use the usual
device-change event. The descriptor keeps its HID identity and original name. A binding UI
can show both with `Standard::Generic::displayName`; for example,
`Axis 1 — X Axis`. Resolve a numbered ID against one device with the existing
`Query::findStandard` helper:

```cpp
const auto elementId = GameWIP::Input::Query::findStandard(
    devices,
    GameWIP::Input::Standard::Generic::axis(1),
    device.id);
```

Generic IDs are numbered independently for each category and logical device;
pair them with the device identity when saving a binding. Numbering follows
each control's HID identity, value kind, and reporting mode. Descriptor changes
can renumber controls. Multi-category controls use the first matching category
in `ControlCategory` order.
Retain the HID identity to verify a binding after descriptor changes.
`ElementInfo::categories` is available whether or not this extension is linked;
generic IDs are assigned only when the extension is registered.

## Decoded controls

Use `DecoderWriter` to group sources identified as the same physical device,
add or remove controls on an existing backend source, and report values for
those controls. Input publishes decoded values through its normal state and
event path. Decoders cannot add standalone sources or replace/discard backend
observations. Set `DecodedElementDescriptor::persistentKey` when multiple
sources in one logical device provide the same decoded control; Input then
publishes one element for those contributions. Leave it empty for a
source-specific control.
`ElementDescriptorView` remains the borrowed backend descriptor type supplied
to decoder callbacks; it retains the backend's provenance metadata.

Every element added through `DecoderWriter` is marked with
`ValueProvenance::DecoderAuthored` and carries a compact `Types::DecoderId`.
Read `ElementInfo::decoder` to identify its author, then call
`System::decoderName` when the registered name is needed. Native and synthetic
elements keep an invalid decoder ID. Decoder IDs are assigned in registration
order for one `System`; they are not persistent identifiers.

Decoders interpret observations from existing sources. An independent source,
such as OpenXR actions or poses, belongs in an Input backend integration rather
than a device decoder. It does not use the Desktop window attachment.

Use `setDeviceMetadata` to contribute an optional display label and known
`DeviceCategory` flags for a source. The backend-reported `DeviceInfo::name`
remains separate; backend names are selected using fixed backend priority and
registration order, without judging label text. Input unions source and decoder
categories after grouping; unknown capabilities remain `None`. When decoders
provide different display labels, the first non-empty label in source and
decoder registration order is used. Passing empty metadata clears this
decoder's contribution for that source.

`DeviceCategory::Mouse` identifies mouse-style controls such as relative
movement, buttons, or wheel input. `DeviceCategory::Pointer` identifies an
absolute pointer-position source, such as a window pointer. A source may report
both when it provides both kinds of input.

```cpp
const auto result = writer.setDeviceMetadata(
    source,
    GameWIP::Input::DeviceMetadataView{
        .displayName = "DualSense",
        .categories = GameWIP::Input::Types::DeviceCategory::GameController | GameWIP::Input::Types::DeviceCategory::TouchSurface |
                      GameWIP::Input::Types::DeviceCategory::Sensor,
    });
if(!result.ok())
{
    return result;
}
```

Use `suppressElement` to hide a backend control from public descriptors,
captured state, and events while the decoder owns it. This does not suppress
opted-in raw reports. Restore it with `restoreElement`; Input also restores it
when the decoder fails or the backend control disappears. Use
`markDiscontinuity` during capture callbacks when the current interval may be
incomplete; immediate descriptor callbacks cannot mark discontinuities.

Standard control identities are labels; they do not filter discovery. Keep
source and local control keys stable for the device. Group only sources that
the decoder can confidently identify as the same device, and use
`IdentityConfidence::DeviceUnique`. The first source in a group retains its
device ID; later IDs resolve to it for the rest of the session.

A decoder start or callback failure disables it, removes its contributed
controls, and increments `Health::totalDecoderFailures`. Other Input backends
and decoders continue operating. `System::decoderFailures()`,
`System::invalidReportFailures()`, and `System::backendFailures()` expose
session failure details. Health totals remain authoritative when details are
capped or allocation fails. Invalid-report and backend-failure details are
allocated lazily and retain up to 256 distinct reasons per open session.
Repeated retained reasons increase their occurrence count; each report whose
details are not retained increments the corresponding `Health::*DetailsOmitted`
counter.
