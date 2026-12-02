@page input_decoders Input device decoders

Include `input/decoder.h` to add optional device-specific decoding. Input does
not enable decoders by default or interpret vendor-specific reports itself.
Without an added decoder, the normal capture path is unchanged.

Register a decoder before opening the system:

```cpp
#include "input/decoder.h"
#include "input/system.h"

#include <memory>

// Provided by the optional decoder module.
std::unique_ptr<GameWIP::Input::Decoder> createDualSenseDecoder();

GameWIP::Input::System input;
const auto added = input.addDecoder("dualsense", createDualSenseDecoder(), {.rawReports = true});
if(!added.ok())
{
    return;
}

if(!input.open().ok())
{
    return;
}
```

`System` owns each decoder and calls it on the owner thread. It copies the
identifier and rejects duplicates. An extension can wrap `addDecoder` with its
own identifier and options.
`input/decoder.h` is optional and is not included by `input/input.h`.

## Decoder batches

Each callback receives borrowed source and element descriptors, backend value
observations, and raw reports only when `DecoderOptions::rawReports` is enabled.
Views remain valid only for the callback. Descriptor changes discovered during
attachment or hotplug are delivered immediately; value and raw-report batches
are delivered during capture. Input does not call decoders with empty batches.

Raw reports use the bounded capacity configured by Input. They are retained
when either the application requests them in `Configuration` or an enabled
decoder opts in. A decoder receives raw reports only for its own opted-in
callback. `maximumProposals` limits the output from one callback and defaults
to 256. Check each writer result. Exceeding the proposal limit or running out of memory rejects the entire callback batch.

## Decoded controls

Use `DecoderWriter` to group sources identified as the same physical device,
add or remove controls on an existing backend source, and report values for
those controls. Input publishes decoded values through its normal state and
event path. Decoders cannot add standalone sources or replace/discard backend
observations.

Standard control identities are labels; they do not filter discovery. Keep
source and local control keys stable for the device. Group only sources that
the decoder can confidently identify as the same device, and use
`IdentityConfidence::DeviceUnique`. The first source in a group retains its
device ID; later IDs resolve to it for the rest of the session.

A decoder start or callback failure disables it, removes its contributed
controls, and increments `Health::totalDecoderFailures`. Other Input backends
and decoders continue operating.
