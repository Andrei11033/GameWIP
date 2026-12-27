@page window_manager_testing Testing and validation

The automated `window_manager` validation module creates hidden Desktop
windows and checks the public API without changing the visible desktop. It
covers:

- one Main, multiple Auxiliary windows, and independent Auxiliary close;
- Main close requests closing the full managed group and remain observable;
- Manual close reporting and dismissal;
- Input setup callback ordering, owner-thread execution, and retry after setup failure;
- structured update state for captured Input and completed Action barriers;
- Manager callbacks running on the owner worker, rejecting recursive calls, and
  repeated Window/Input round trips;
- Shared and Dedicated Action worker placement, role scopes, and explicit
  device-wide policy changes;
- distinct Input surfaces and provider-anchor rebinding when an attached
  Auxiliary window is removed.

Run the module with the standard validation runner:

```text
GameWIPTests --test-module=window_manager
```

The Input surface rebind check is compiled when the selected platform builds
`GameWIP::InputDesktop`. Other tests use the platform-neutral Manager and
Desktop APIs.

For visible preset review, use an interactive Windows desktop and inspect
`openMain`, `openTool`, `openDebug`, and `openExtension` against the behavioral
table in @ref window_manager_library. The extension check needs a second
monitor; verify borderless fullscreen placement there, Main minimize/restore
mirroring, and independent close. Do not run these visible checks in a
headless test session.
