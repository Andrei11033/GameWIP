@page window_manager_package Package and ABI

The supported public target is `GameWIP::WindowManager`, built as the shared
`WindowManager` library. Its installed public API is
`window_manager/window_manager.h` and the generated
`window_manager/window_manager_export.h`.

The package config finds exact-version Desktop, Input, Action, and Status
packages. When the selected platform builds InputDesktop, the config also
finds that package because WindowManager uses it to attach shared Input to
Desktop windows. Consumer projects only need to find WindowManager before
linking `GameWIP::WindowManager`.

WindowManager uses Desktop's native window services. On Windows, add both
Desktop application manifest requirements to the executable target:

```cmake
gamewip_attach_application_manifest(TARGET MyGame COMMON_CONTROLS_V6 PER_MONITOR_V2)
```

`COMMON_CONTROLS_V6` selects the Common Controls implementation required by
Desktop's window APIs. `PER_MONITOR_V2` enables the per-monitor display
behavior used by extensions. The manifest belongs to the application
executable, so the WindowManager library cannot add it on the application's
behalf.

The installed-consumer validation checks the combined package set, an isolated
WindowManager-only consumer, the exact installed header inventory, and the
exported symbol allowlist. Runtime dependencies remain owned by the installed
library packages.
