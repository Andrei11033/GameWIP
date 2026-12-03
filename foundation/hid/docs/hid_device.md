@page hid_device HID device transport

`GameWIP::HID::DeviceConnection` is built separately as `GameWIP::HIDDevice`.
It enumerates native interfaces and provides checked Input, Output, and bounded
asynchronous Feature-report access. The portable parser and codecs do not open
devices or depend on a transport backend.

Transport methods use report bytes without a report-ID prefix when the descriptor
does not use report IDs. Native backends add or remove any required transport
prefixes. Interfaces with only Output or Feature reports can still be opened.

Windows user-mode HID APIs expose preparsed capabilities rather than the raw
report descriptor. Native capability layouts retain field metadata but do not
claim bit offsets; portable bit-level reads return `Unsupported` for those
fields.

Windows also reports the maximum Feature-report length for the whole HID
collection, including the report ID. Native Feature layouts therefore use that
upper bound for each report ID; callers should keep configured limits bounded
and size request storage from the opened descriptor.
