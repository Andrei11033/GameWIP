@page input_decoders Input device decoders

Include `input/decoder.h` to add optional device-specific decoding. The base
Input library does not enable decoders or interpret vendor-specific reports.
Without an added decoder, the normal capture path is unchanged.

The GameWIP build enables available extensions by default. Set
`GAMEWIP_BUILD_INPUT_EXTENSIONS=OFF` to omit them. The GameWIP runtime links and
registers each built extension before opening Input. Applications using Input
directly must link `GameWIP::InputDualSense` and register it before opening the
system:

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

`System` owns each decoder and calls it on the owner thread. It copies the
identifier and rejects duplicates.
`input/decoder.h` is optional and is not included by `input/input.h`.

## Adding an extension

Place each extension in a child directory of `engine/input/extensions` with its
own `CMakeLists.txt`. CMake discovers those directories and adds their targets
to the runtime catalog. Register the target and entry point once:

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

## Decoded controls

Use `DecoderWriter` to group sources identified as the same physical device,
add or remove controls on an existing backend source, and report values for
those controls. Input publishes decoded values through its normal state and
event path. Decoders cannot add standalone sources or replace/discard backend
observations. Set `ElementDescriptorView::persistentKey` when the same decoded
control is supplied by multiple sources in one logical device; Input then
publishes one element for those source contributions. Leave it empty for a
source-specific control.

Use `setDeviceMetadata` to contribute an optional display label and known
`DeviceCategory` flags for a source. The backend-reported `DeviceInfo::name`
remains unchanged. Input unions source and decoder categories after grouping;
unknown capabilities remain `None`. When grouped sources or decoders provide
different labels, the first non-empty label in source order and decoder
registration order is used. Passing empty metadata clears this decoder's
contribution for that source.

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
and decoders continue operating. `System::decoderFailures()` and
`System::invalidReportFailures()` expose the session's aggregated failure
details; `Health` remains the authoritative count if detail allocation fails.
