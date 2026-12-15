# Setup implementation

This directory implements setup behind the root `setup.bat` and `setup.sh`
entry points. Contributors looking to install or repair their
environment should use the generated
[environment setup manual](../../docs/doxygen/environment_setup.md). The
details below are for maintainers changing what setup installs or how it
verifies the machine.

Windows and Linux setup require PowerShell 7.7 or newer. If no compatible
version is found, the entry point asks before installing the verified,
project-managed runtime.

## Layout

- `windows.bat` and `setup.sh` forward arguments to the shared PowerShell entry
  point, `Setup.ps1`.
- `Setup.ps1` owns action dispatch, consent, execution plans, and final
  verification. The persistent menu is rendered by the shared console backend.
- `../lib/Operation.ps1` and `../lib/Operation/` own the shared lifecycle,
  consent, process cleanup, and receipts. `../lib/Process.ps1` owns native
  launch and `../lib/Process/` owns process capture and named commands.
  `../lib/Runs.ps1` and `../lib/Runs/` own retained records and history.
- `config/setup.json` owns setup action/menu metadata and provider-host bootstrap
  IDs only; it does not duplicate machine packages or tool versions.
- `platform/linux/` owns Linux package installation, verified CMake archives,
  and Linux uninstall behavior.
- `platform/windows/` owns Windows-only setup providers and Windows uninstall behavior.
- `lib/` contains shared setup and uninstall operations loaded on both hosts.
- `config/editors.json` declares selectable editors and their handlers. VS Code
  is the default; Visual Studio is optional.
- `../config/project-tools.json` is the single project-tool, provider-package,
  dependency, detection, capability, version-policy, and repository-reference
  authority consumed by setup and the project helper. Existing-provider tools
  and references are added as data, without tool-specific update branches.
- `editor/gamewip-workflows/` is the declarative VS Code workflow extension.

Per-checkout editor selection is stored as disposable advisory state in
`<storage-root>/state/editor-selection.json` (default
`build/gamewip/state/editor-selection.json`).
Noninteractive first use selects the configured default.

Helper storage defaults to `build/gamewip`. `GAMEWIP_STORAGE_ROOT` can select
another path beneath `build/`. MSYS2 and managed tools default to `tools/msys2`
and `tools/managed` below that root. Root overrides can select existing
installations outside `build/`; new GameWIP-managed roots stay under `build/`.
Setup asks before reusing a discovered MSYS2 installation and lists package
changes in its plan. Relative managed-root overrides resolve below the storage
root. APT, pacman, and WinGet keep host packages outside the checkout; Linux
package changes are listed before confirmation. Linux setup records packages
that were missing before installation, so uninstall can list those exact
packages. CachyOS uses `pacman -Syu`, which upgrades the system. VS Code
extensions and keybindings use the user's editor directories. Setup does not
install or update VS Code; if it is missing, setup skips its integration.
Windows setup asks before installing Visual Studio when selected. `-Yes`
approves the displayed plan. To reuse the previous combined MSYS2 layout, set
the managed-tools root to the `GameWIPTools` child of MSYS2.

## Behavior that setup must preserve

Machine-changing interactive actions require Automatic, Manual, or Cancel
consent. Named actions preserve nonzero exit codes. The menu catches an action
failure, prints its concise cause, and returns to the full action list.

`Invoke-GameWipSetupNative` uses the shared native-process runner, inherits the
selected `Stream`, `Summary`, or `LogOnly` output policy,
and reports successful exit codes. Named setup actions retain the same
action-scoped run structure as the project helper under
`<storage-root>/runs/<timestamp>_setup-<action>/` (default
`build/gamewip/runs/`), including step logs, summaries, and a manifest. Stages
print source and destination paths,
selected options, reasons for skips, and verification results. Do not hide
installer, pacman, Git, compiler, or documentation diagnostics in new code.
MSYS2 pacman update and install commands make up to three visibly logged attempts,
waiting two seconds between failures, and propagate the final command error if
all attempts fail.

On Windows, full setup prepares MSYS2 and its declared packages. On Ubuntu and
Debian, it refreshes apt indexes and installs the Linux host packages declared
in `platform/linux/host.json`. On CachyOS, it uses `pacman -Syu --needed`, which
performs a full system upgrade before installing those packages. On Ubuntu and
Debian, apt installs missing packages without upgrading installed packages.
Linux setup installs the pinned CMake archive when the system version is older
than the project minimum, then ensures declared project tools such as
LLVM-MinGW and Zig through their providers. Windows-only actions are hidden on
Linux, and named invocations report the host restriction.

Repair reapplies missing requirements without advancing project pins. Update
also updates the checkout and environment packages. Both retain dependency
revisions recorded by the checkout and refuse dirty trees, missing upstreams,
and non-fast-forward merges. When no MSYS2 root is configured, Windows setup
checks common install locations, `PATH`, and uninstall records. It asks before
reusing a discovered installation; otherwise it extracts the base archive
under the build tree. Set `GAMEWIP_MSYS2_ROOT` to select an existing installation.

`setup.bat update` and `setup.sh update` own environment and package-manager
updates. The separate
`gamewip tool update` workflow advances reviewed project tool/version policy
and exact pins through a staged, source-preserving compare-and-set plan; setup
does not silently advance those pins.

Complete, repair, and update setup actions prepare or reuse the sources and
packages recorded in `../config/dependencies.json`; they do not select newer
dependency versions. The read-only environment check verifies that every cached
source and manifest entry matches the current lock file. The explicit
`setup.bat deps` action runs the same preparation step without duplicating
dependency logic. Advance Tracy or Google Benchmark pins through the separate
`gamewip deps update` workflow, which reviews stable source tags before changing
the lock.

The editor stage integrates only installed editors. If VS Code is installed,
integration installs Microsoft C++/CMake extensions and packages the local
workflow extension as a VSIX so the VS Code CLI installs and reports it like any
other extension. It also writes
a marked, repository-guarded block at the end of the user's
`keybindings.json`, after preserving the original under
`<storage-root>/state/vscode-keybindings.json`; later runs replace only that
block. This is required because VS Code user rules outrank extension defaults.

The Tracy stage builds profiler tools for the host. Windows rebuilds the
complete tool set from the locked source with UCRT64 GCC/Ninja, then stages the
verified executables and required DLLs under
`<managed-tools-root>/tools/tracy/windows`.
Linux builds Wayland and X11 profiler variants with CMake/Ninja, then selects
the one matching the active desktop session. It installs both under
`<managed-tools-root>/tools/tracy/linux` and uses the system display libraries
and loader. Tracy warns that `libwayland-client` versions below 1.22 have
reduced functionality. Both hosts keep build caches under
`<storage-root>/cache/tracy` and stage candidates under
`<storage-root>/temp/<operation-id>` before replacing the managed installation.

Focused `docs` builds, verifies, and opens the generated manual after normal
local-mutation consent. `-Preview` prints that plan without configuring,
building, or opening anything. Complete
setup/update/repair builds the same manual without launching a browser.

An extracted GitHub ZIP is supported. After Git is available, repository setup
initializes metadata in place, connects the official remote, compares fetched
branches with the extracted files, and asks which branch to track. Existing
interactive checkouts also offer a branch choice; `-Branch` supplies it for
automation. Branch switches refuse tracked local changes. Extracted files remain
untouched while the locked dependency cache is prepared by the normal setup
flow.

With the default storage root, Windows MSYS2 and managed tools use
`build/gamewip/tools/msys2` and `build/gamewip/tools/managed`; Linux managed
tools use `build/gamewip/tools/managed`. The root variables above can select
existing installations. Setup lists and asks before adopting a non-empty
external tools root without an ownership marker; noninteractive setup fails
closed. New managed roots stay under `build/`.

Uninstall is available on Windows and Linux. It removes the checkout's entire
`build/` directory after setup exits, plus recorded setup-owned extensions and
system packages. It preserves checkout sources and configuration, unrecorded
external resources, and existing installations outside `build/`. Run uninstall
through `setup.bat` or `setup.sh` so the launcher can remove the active helper
runtime and its receipts safely.

Linux uninstall validates the managed PowerShell runtime's text marker
separately from JSON-marked archive tools, preserving the runtime that is
currently executing the helper.

## Adding or changing setup behavior

Prefer data over new orchestration branches:

- Add an ordinary project tool or justified provider dependency to
  `../config/project-tools.json` using the owning provider metadata.
- Add action/bootstrap metadata to `config/setup.json`; keep Linux package sets
  in `platform/linux/host.json`.
- Add an editor entry with a unique key and handler name; implement a handler
  only when existing behavior cannot support it.
- Add new stages as one library operation, one `config/setup.json` entry, and an
  explicit registration in `Orchestration.ps1`.

Every stage must be rerunnable, scoped to the checkout or selected machine
requirements, explicit about changes, and followed by verification.
