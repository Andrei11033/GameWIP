@page hid_device HID device transport

`GameWIP::HID::DeviceConnection` and `GameWIP::HID::DeviceMonitor` are built
separately as `GameWIP::HIDDevice`. They provide native interface discovery,
checked Input and Output access, and bounded asynchronous Feature-report access.
The portable parser and codecs do not open devices or depend on a transport
backend.

`enumerateDevices()` performs a synchronous scan. Use `DeviceMonitor` when
discovery must not block a frame or other latency-sensitive thread. `open()`
starts a worker and returns without waiting for its initial scan. `poll()` is
nonblocking: it returns `success(false)` when no new snapshot is ready, or
replaces the caller's vector with the latest completed snapshot and returns
`success(true)`. If multiple scans complete before a poll, only the newest
snapshot is retained. The monitor responds to native HID arrival and removal
notifications and does not periodically scan. Notification queue overflow
triggers a fresh scan. If the native notification source cannot start or stops
working, the worker publishes the error and one final snapshot, then stops;
reopen the monitor to retry notification setup or use `enumerateDevices()` for
an explicit scan.

```cpp
#include "hid/device.h"

GameWIP::HID::DeviceMonitor monitor;
if(!monitor.open().ok())
{
    return;
}

std::vector<GameWIP::HID::Types::DeviceInfo> devices;
for(;;)
{
    const auto updated = monitor.poll(devices);
    if(!updated.ok())
    {
        break;
    }
    if(updated.value())
    {
        // This is a complete replacement snapshot. `accessible` reports
        // whether enumeration could open a probe handle, not guaranteed I/O.
        break;
    }
    // Continue the app loop; poll never waits for the worker.
}
monitor.close();
```

Use a snapshot's UTF-8 `DeviceInfo::path` to open a connection. Names, serial
numbers, and vendor/product IDs can be unavailable; the path is the
transport locator for the current enumeration and should not be treated as a
portable persistent identity. `accessible` indicates the probe result only;
permissions or another process may still prevent the requested open.

`DeviceConnection::descriptor()` returns the opened interface's report layout.
`readInput()` returns one complete Input report into caller storage; pass those
bytes to `decodeInputReport()` or the portable HID codec. `writeOutput()` takes
one complete Output report, including its report-ID byte when the descriptor
uses IDs. Native backends add or remove any platform-specific transport
prefixes. `writeOutput()` returns `Result<void>`, with failure details available
through its status. Interfaces with only Output or Feature reports can still be opened.
Passing a zero timeout to `readInput()` polls without waiting and returns
`WouldBlock` when no report is ready. It returns `ResourceBusy` when another
operation owns the connection's I/O path. Serialize connection operations from
the caller; do not read and close or issue concurrent writes through the same
connection.

```cpp
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <span>
#include <vector>

#include "hid/device.h"
#include "hid/report.h"

GameWIP::HID::DeviceConnection connection;
if(!connection.open(device).ok())
{
    return;
}

const GameWIP::HID::Types::Descriptor *descriptor = connection.descriptor();
if(descriptor != nullptr)
{
    const auto capacity = GameWIP::HID::maximumDecodedInputValues(*descriptor);
    std::size_t maximumReportBytes = 0;
    for(const GameWIP::HID::Types::ReportLayout &layout : descriptor->reports)
    {
        if(layout.type == GameWIP::HID::Types::ReportType::Input)
        {
            const std::size_t reportIdBytes = descriptor->usesReportIds ? 1U : 0U;
            maximumReportBytes = std::max(maximumReportBytes, layout.byteLength() + reportIdBytes);
        }
    }

    if(capacity.ok() && maximumReportBytes != 0)
    {
        std::vector<std::byte> report(maximumReportBytes);
        std::vector<GameWIP::HID::Types::DecodedInputValue> values(capacity.value());
        const auto read = connection.readInput(report, std::chrono::milliseconds::zero());
        if(read.ok())
        {
            const auto decoded = connection.decodeInputReport(
                std::span<const std::byte>{report}.first(read.value()), values);
            if(decoded.ok())
            {
                for(const GameWIP::HID::Types::DecodedInputValue &value :
                    std::span<const GameWIP::HID::Types::DecodedInputValue>{values}.first(decoded.value()))
                {
                    // Inspect value.fieldIndex, value.valueIndex, value.kind, and value.rawValue.
                }
            }
        }
        // WouldBlock is the normal result when a nonblocking read has no report.
    }
}
connection.close();
```

Reuse the buffers in a hot path. Check every returned status; an opened
interface may expose reports unsupported by a given native transport operation.

Feature-report operations allocate their bounded queues and start one worker
only when the first request is accepted. Use `requestFeatureReport()` to read
one report by ID or `requestFeatureReportWrite()` to write a complete validated
report. Both return request IDs and complete through `pollFeatureReport()`.
Queue saturation returns `ResourceBusy`, and queue or worker creation failures
are returned by the request call. `close` stops the worker, waits for any active
native operation to finish, and discards queued requests and unread
completions.

`pollFeatureReport()` returns a completion record for the oldest completed
request. The outer result reports whether polling succeeded; inspect
`completion.operationStatus` for the native operation result. For reads,
`completion.bytesWritten` bounds the bytes copied to the supplied destination.
For writes, it reports how many bytes were sent and the destination is unused.
A report completion may fail even when the poll itself succeeds.

Windows user-mode HID APIs expose preparsed capabilities rather than the raw
report descriptor. Native capability layouts retain field metadata but do not
claim bit offsets; portable bit-level reads return `Unsupported` for those
fields.

On Windows, `hid/win32/raw_input_decoder.h` provides
`GameWIP::HID::Win32::RawInputDecoder` for HID reports received through Raw
Input. The decoder opens the interface without read or write access, but does
not register a window for Raw Input. It removes the leading zero report-ID byte
from unnumbered reports before decoding. Serialize operations on one decoder;
its descriptor pointer remains valid until the open state is closed, replaced,
or destroyed.

Windows also reports the maximum Feature-report length for the whole HID
collection, including the report ID. Native Feature layouts therefore use that
upper bound for each report ID; callers should keep configured limits bounded
and size request storage from the opened descriptor.
