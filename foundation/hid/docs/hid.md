@page hid HID report library

`GameWIP::HID` is a portable HID report-descriptor parser, layout model,
checked report codec, usage-name catalog, and canonical descriptor builder. It
does not discover devices or perform transport I/O. Those operations are
provided separately by `GameWIP::HIDDevice`.

The portable API owns parsed descriptor data. Parsing and descriptor generation
may allocate; `ReportReader`, `ReportWriter`, and `decodeInputReport` operate on
caller-owned report buffers and do not allocate while reading or writing report
values.

## Include and link

```cpp
#include "hid/hid.h"

// Link GameWIP::HID for descriptor parsing, report codecs,
// usage names, versions, and descriptor generation.
```

`hid/hid.h` is the umbrella for the portable API. `hid/device.h` is a separate
optional header and target for device discovery and I/O; see
@ref hid_device.

## Parse and inspect a report descriptor

Parse untrusted descriptors with the default resource bounds, or supply tighter
limits for an application with a stricter input budget:

```cpp
const auto parsed = GameWIP::HID::parseReportDescriptor(descriptorBytes);
if(!parsed.ok())
{
    // Handle parsed.status(). The result carries the precise failure code.
    return;
}

const GameWIP::HID::Types::Descriptor &descriptor = parsed.value();
for(const GameWIP::HID::Types::Field &field : descriptor.fields)
{
    // Inspect report type/ID, bit layout, logical and physical ranges,
    // flags, collection, and the field's declared usage ranges.
}
```

`Descriptor::fields`, `reports`, and `collections` are owned semantic tables;
the `*Offset` and `*Count` fields index their corresponding compact range
arrays. Report bit offsets exclude a report-ID prefix. `findReport()` resolves a
layout by report type and ID, and `usageRange()` resolves one declared usage
range. `usageAt()` resolves per-usage Variable fields; Array fields are numeric
selectors, so a value index in an Array does not identify a usage by itself.
Surplus values in a Variable field use its final declared usage.

`decodeFieldFlags()` and `encodeFieldFlags()` convert the defined HID Main-item
bits to and from `FieldFlags`. Reserved bits are ignored by decoding and are
not emitted by encoding; `Field::rawFlags` retains the source bits.

Unknown usages remain numeric and are not parse failures. Unknown or reserved
descriptor items are preserved in `opaqueItems` and `opaqueData`, and set
`Descriptor::complete` to `false`. The parser does not claim semantic knowledge
of opaque items, and the builder does not provide byte-for-byte round-tripping.
Use the completeness flag when an application requires a fully interpreted
layout.

Default `ParseLimits` bound descriptor bytes, fields, local ranges, collection
nesting, report payload bytes, and Global Push depth. Pass explicit limits when
processing descriptors from devices or files with a smaller application
budget:

```cpp
const auto parsed = GameWIP::HID::parseReportDescriptor(
    descriptorBytes,
    {.maximumDescriptorBytes = 16384, .maximumFields = 2048, .maximumReportBytes = 4096});
```

## Read Input reports

`reportView()` validates a complete report buffer and separates its report ID
from the payload. Without report IDs, the report buffer is already the payload.
`ReportReader` then reads a scalar by descriptor field index and value index:

```cpp
using namespace GameWIP::HID;

const auto view = reportView(descriptor, Types::ReportType::Input, reportBytes);
if(!view.ok())
{
    return;
}

const ReportReader reader{descriptor, view.value()};
if(!reader.status().ok())
{
    return;
}

const Types::Field &field = descriptor.fields[fieldIndex];
if(field.logicalMinimum < 0)
{
    const auto value = reader.readSigned(fieldIndex, valueIndex);
    if(value.ok())
    {
        // Use the signed descriptor logical value.
    }
}
else
{
    const auto value = reader.readUnsigned(fieldIndex, valueIndex);
    if(value.ok())
    {
        // Use the unsigned descriptor logical value.
    }
}
```

For a reusable flat list of scalar Input values, size caller storage once with
`maximumDecodedInputValues()` and pass it to `decodeInputReport()`. Each
`DecodedInputValue` identifies its field and value index, with a value kind and
raw integer bits. A `Null` value is reported distinctly. Buffered-byte fields
are intentionally omitted from that scalar list; use `ReportReader::readBytes`
for those fields or retain the original report bytes.

The codec returns HID logical values. It does not apply the field's physical
unit, exponent, or physical-range scaling. Applications and Input decoders can
use the field metadata to interpret those values. Native capability descriptors
may not expose bit offsets, so portable bit-level `ReportReader` and
`ReportWriter` operations return `Unsupported` for those fields; the device
transport can still decode values through the operating system's native HID
API.

HID Button-page fields and Array fields have different semantics. In a parsed
report descriptor, an Array field contains numeric selectors, even when its
usages are Button-page usages. Native capability layouts can expose per-usage
Boolean button states instead. Use `decodedInputKind(descriptor, field)` and
`decodedInputUsesPerUsageValues(descriptor, field)` to interpret the returned
shape without guessing from the usage page alone.

## Build Output and Feature reports

`ReportWriter` writes values into a caller-owned payload using the same parsed
layout. It checks field indices, report type, value counts, and logical ranges.
Call `clear()` first when the payload should begin with zeroed data and padding:

```cpp
const auto *layout = findReport(descriptor, Types::ReportType::Output, reportId);
if(layout == nullptr)
{
    return;
}

const std::size_t idBytes = descriptor.usesReportIds ? 1U : 0U;
std::vector<std::byte> report(layout->byteLength() + idBytes);
if(idBytes != 0)
{
    report[0] = static_cast<std::byte>(reportId);
}

const std::span<std::byte> payload = std::span<std::byte>{report}.subspan(idBytes);
ReportWriter writer{descriptor, Types::ReportType::Output, reportId, payload};
if(!writer.status().ok() || !writer.clear().ok() || !writer.writeUnsigned(fieldIndex, logicalValue).ok())
{
    return;
}

// `report` is now the complete transport report, including the optional ID.
```

Reuse the vector or another suitably sized buffer in a hot path. The example
allocates to keep buffer ownership visible. `ReportReader` can read Output and
Feature layouts too; `readBytes()` handles byte-aligned buffered fields.
Writer operations return `Result<void>`; use `status()` on a failed result to
inspect its error.

## Generate a canonical descriptor

`DescriptorBuilder` creates a valid report descriptor from structured
collections and fields. It is useful for generated devices, test fixtures, and
virtual-device layouts:

The fallible construction operations return `Result<void>` and preserve their
failure status for inspection.

```cpp
using namespace GameWIP::HID;

const std::array axisUsages{
    Types::UsageRange{.first = {.page = 0x01, .id = 0x30}, .last = {.page = 0x01, .id = 0x31}},
};

DescriptorBuilder builder;
if(!builder.beginCollection({.usages = axisUsages, .type = Types::CollectionType::Application}).ok())
{
    return;
}

const FieldDefinition axes{
    .usages = axisUsages,
    .flags = {.variable = true},
    .logicalMinimum = -32768,
    .logicalMaximum = 32767,
    .bitSize = 16,
    .reportCount = 2,
    .reportType = Types::ReportType::Input,
};
if(!builder.addField(axes).ok() || !builder.endCollection().ok())
{
    return;
}

const auto generated = std::move(builder).finish();
if(!generated.ok())
{
    return;
}
```

The builder emits a canonical descriptor from the requested semantics. It does
not preserve source item ordering, opaque items, or original encodings, and it
does not promise byte-identical output. Creating or registering a virtual
device still requires a platform transport implementation.

## Usage names and standards versions

`usageInfo()` and `usagePageName()` provide names from the checked-in HID Usage
Tables data. Unknown values remain usable numeric identities and return empty
names:

```cpp
const GameWIP::HID::UsageInfo info = GameWIP::HID::usageInfo({.page = 0x01, .id = 0x30});
// info.pageName is "Generic Desktop" and info.name is "X" for this usage.
```

`getStandardsVersion()` reports the HID Class Definition version used by the
parser separately from the HID Usage Tables version used by the name catalog.
Update these standards independently: change the class version in
`core/version/standards.cpp`; for Usage Tables, update the upstream version and
source digests in `tools/usage_tables.json`, verify the fetched official data,
then regenerate `internal/generated/usage_data.cpp` with
`tools/generate_usage_data.py`. The generated file is not hand-edited.

## Device transport

Use `GameWIP::HID::DeviceConnection` and `DeviceMonitor` from the separate
`GameWIP::HIDDevice` target for native discovery, Input and Output transport,
and asynchronous Feature reports. See @ref hid_device for lifecycle, thread,
buffer, and transport details. The portable `GameWIP::HID` target can parse
saved descriptors and reports without any connected device.

## Guides

- @subpage hid_usage_tables - Update and verify the pinned Usage Tables data.
