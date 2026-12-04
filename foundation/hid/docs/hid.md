@page hid HID report library

`GameWIP::HID` parses HID report descriptors into an owned, platform-neutral
layout. `ReportReader` and `ReportWriter` use checked caller-provided buffers;
the codec does not allocate while reading or writing report values.

`DescriptorBuilder` emits canonical descriptors from a structured definition.
It does not preserve original item ordering or promise byte-for-byte output.
Unknown usages remain numeric. Unknown descriptor items are retained as opaque
data and mark the parsed layout incomplete.

Device I/O is separate in `GameWIP::HID::DeviceConnection`, built as
`GameWIP::HIDDevice`. See `hid_device.md` for the transport contract.

The HID Class Definition and HID Usage Tables are versioned independently.
`getStandardsVersion()` reports both versions used by the library. Update the
class version in `core/version/standards.cpp`; update the Usage Tables pin and
checksums in `tools/usage_tables.json` before regenerating its lookup table.

## Guides

- @subpage hid_usage_tables - Update the pinned Usage Tables data.
