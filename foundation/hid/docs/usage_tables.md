@page hid_usage_tables HID Usage Tables data

Usage names come from the machine-readable attachment embedded in the pinned
USB-IF HID Usage Tables PDF. The PDF remains the source of truth; unintegrated
HUT Review Requests are not applied automatically.

The checked-in lookup table is generated from that attachment. The pin and
checksums are in `tools/usage_tables.json`; source downloads and candidates stay
under `build/gamewip/cache/hid`.

```powershell
.\gamewip.bat hid-usage status
.\gamewip.bat hid-usage verify
.\gamewip.bat hid-usage regenerate
```

On Linux, use `bash ./gamewip.sh` with the same arguments. Add `-Offline` to
verification or regeneration to use only verified cached files. The helper
uses the managed Python tool and retains command output in its operation logs.
Setup installs the pinned `pypdf` version used to extract the PDF attachment.

The Python script remains available for direct use:

```text
python foundation/hid/tools/usage_tables.py status
python foundation/hid/tools/usage_tables.py verify --offline
```

Review the upstream PDF when updating the pin. Approved Review Requests are
included only when a later published Usage Tables version integrates them.

Unknown usages still retain their numeric page and identifier. The lookup
returns an empty name for values that the pinned tables do not define.
