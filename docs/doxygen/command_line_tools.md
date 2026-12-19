@page project_command_line_tools Command-line tools

GameWIP exposes `gamewip.bat` on Windows and `gamewip.sh` on supported Linux
hosts. Setup uses `setup.bat` or `setup.sh` in the same way. The project helper
uses positional command words for selection and shared switches for execution
policy. With no action, it opens the interactive project menu.

`gamewip.bat --help`, `gamewip.bat -h`, and `gamewip.bat -?` are Windows help
aliases. On Linux, use `bash ./gamewip.sh --help`.

The project menu hierarchy lives in `scripts/config/commands.json`; setup menu
entries live in `scripts/setup/config/setup.json`. Their schemas and runtime
checks reject duplicate keys, unknown handlers, and incomplete menu catalogs
before use. The shared menu behavior is described in @ref
project_environment_setup.

Type a listed menu key or number, then press Enter. Yes/no prompts accept `y`
or `n`; Enter uses the displayed default. Enter `q` to cancel menus or yes/no
prompts. Multi-selections accept comma-separated numbers such as `2,3,5,6`;
submit a blank line to finish.
Tool previews and updates use one plan, consent decision, and validation
boundary for the whole selection.

## Common syntax

```powershell
.\gamewip.bat <action> [command] [target] [options]
```

The examples below use Windows PowerShell. On Linux, pass the same arguments to
`bash ./gamewip.sh`; for example, `bash ./gamewip.sh build dev`.

Examples:

```powershell
.\gamewip.bat build test
.\gamewip.bat test test
.\gamewip.bat target -TargetPlatform windows -TargetArchitecture arm64
.\gamewip.bat module unicode
.\gamewip.bat hid-usage status
.\gamewip.bat run game-dev -BuildBeforeRun -LogLevel trace -InputDebug -SensorDebug -WindowEvents
.\gamewip.bat quality check
.\gamewip.bat quality hygiene status
.\gamewip.bat tool status
.\gamewip.bat tool ensure all
.\gamewip.bat workflow run release-check -Preview
.\gamewip.bat history show latest
```

Use positional words to select commands and targets; use switches for execution
policy.

## Actions

| Action | Purpose |
| --- | --- |
| `menu` | Open the interactive project menu. |
| `ready` | Check complete project readiness. |
| `git` | Run guarded repository operations such as status, fetch, switch, update, cleanup, create, push, and log. |
| `workflow` | List, inspect, preview, or dispatch approved GitHub workflows. |
| `unicode` | Inspect, verify, or regenerate pinned Unicode data. |
| `hid-usage` | Inspect, verify, or regenerate pinned HID Usage Tables data. |
| `format` | Check or apply maintained C/C++ formatting. |
| `quality` | Run, fix, or summarize the repository quality policy. |
| `tool` | List tools, report status, check upstream versions, install or repair declared versions, or update reviewed pins. |
| `links` | Run the maintained Markdown-link checker. |
| `deps` | Check/prepare the shared cache or review and advance pinned Git source dependencies. |
| `target` | Select the Windows or Linux build platform and AMD64 or ARM64 architecture. |
| `config` | Configure one visible CMake preset. |
| `build` | Ensure configuration and build one preset. |
| `test` | Ensure prerequisites and run one CTest preset. |
| `module` | Run all correctness modules or one named module. |
| `wizard` | Interactively assemble a supported validation invocation. |
| `stress` | Repeat a validation module with bounded parallelism. |
| `run` | Build or run one declarative project command and configure supported game runtime options. |
| `runtime` | Interactively select a game executable, configure runtime options, and run it. |
| `bundle` | Run one declarative multi-step bundle. |
| `doc` | Build generated documentation. |
| `analyze` | Run the supported C++ static-analysis preset. |
| `cov` | Run the coverage validation workflow. |
| `asan` | Run AddressSanitizer tests for the selected Windows target; `-BuildGame` also builds the runtime executable. AMD64 only. |
| `ubsan` | Run UndefinedBehaviorSanitizer tests for the selected Windows target; `-BuildGame` also builds the runtime executable. |
| `bench` | Measure, dry-run, list, or compare benchmarks. |
| `history` | List, inspect, or clean owned helper run history. |
| `list` | Print the current action/catalog values. |
| `help` | Print helper usage. |

Use the action names above; help flags are covered separately.

## Subcommands and targets

The second positional word is the action-specific command or selection. The
third is used only when another selector is required.

`target` selects a platform and architecture. Omit both target options to
choose interactively; supply both to select a target directly. Linux targets
use Zig; full project builds wait for Linux platform backends.

The quality-hygiene selector may be `standard`, `deep`, a configured check ID,
`list`, or `status`.
Unicode verification and regeneration accept `-ClangFormatPath` when a specific
formatter is required.
HID Usage Tables verification and regeneration accept `-PythonPath` and
`-Offline`.

```powershell
.\gamewip.bat git status
.\gamewip.bat git switch feature/example
.\gamewip.bat workflow list
.\gamewip.bat workflow run release-check
.\gamewip.bat unicode verify
.\gamewip.bat hid-usage verify
.\gamewip.bat format check
.\gamewip.bat quality check
.\gamewip.bat quality status
.\gamewip.bat quality hygiene
.\gamewip.bat quality hygiene standard
.\gamewip.bat quality hygiene deep
.\gamewip.bat quality hygiene unused-includes
.\gamewip.bat quality hygiene list
.\gamewip.bat tool status
.\gamewip.bat tool ensure quality
.\gamewip.bat tool update all -Preview
.\gamewip.bat deps check
.\gamewip.bat deps prepare
.\gamewip.bat deps check-updates
.\gamewip.bat deps update tracy -Preview
.\gamewip.bat deps update tracy
.\gamewip.bat deps update all -Preview
.\gamewip.bat target
.\gamewip.bat target -TargetPlatform windows -TargetArchitecture amd64
.\gamewip.bat target -TargetPlatform windows -TargetArchitecture arm64
.\gamewip.bat target -TargetPlatform linux -TargetArchitecture amd64
.\gamewip.bat target -TargetPlatform linux -TargetArchitecture arm64
.\gamewip.bat config test
.\gamewip.bat build test
.\gamewip.bat config test -Offline
.\gamewip.bat build test -Offline
.\gamewip.bat test test
.\gamewip.bat test test -CleanBuild
.\gamewip.bat module filesystem
.\gamewip.bat stress logger
.\gamewip.bat run benchmark-dry-run
.\gamewip.bat runtime
.\gamewip.bat bundle quick
.\gamewip.bat bench dry-run
.\gamewip.bat bench compare -BaselinePath before.json -CandidatePath after.json
.\gamewip.bat history list
.\gamewip.bat history list all
.\gamewip.bat history show latest
.\gamewip.bat history clean all
```

Use `gamewip.bat list` for current presets, modules, project commands, bundles,
benchmark profiles, and guarded workflows. The `wizard` composes common
validation options and applicable module-specific options declared by the helper
catalog. Focused module runs expose those options automatically; all-module runs
offer them only when selected, and skipped modules are not offered. `gamewip.bat
list` shows their option IDs. This metadata controls composition and
presentation. Argument semantics remain owned by the validation runner and
module implementation.

## Shared options

| Option | Purpose |
| --- | --- |
| `-Command <value>` | Explicitly bind the second positional selector when scripting. |
| `-Target <value>` | Explicitly bind the third positional selector when scripting. |
| `-PythonPath <path>` | Override Python resolution for supported maintenance work. |
| `-ClangFormatPath <path>` | Override clang-format resolution. |
| `-UnicodeDataPath <path>` | Override the pinned Unicode source-data directory. |
| `-RefreshUnicodeData` | Refresh official Unicode data before verification/regeneration. |
| `-Offline` | Use only cached sources for supported build and data commands. |
| `-WorkflowKind <all\|issue\|pull_request>` | Narrow project-reconciliation workflow scope. |
| `-ItemNumber <number>` | Select the issue or pull request for a narrowed workflow. |
| `-ReleaseCommit <sha>` | Supply the exact release-finalization commit. |
| `-BenchmarkProfile <quick\|standard\|stable>` | Select benchmark policy. |
| `-NameFilter <regex>` | Select benchmark names. |
| `-Repetitions <count>` | Override benchmark repetitions. |
| `-MinimumTime <value>` | Override benchmark minimum measurement time. |
| `-OutputPath <path>` | Select an explicit retained benchmark/comparison output. |
| `-OutputFormat <json\|csv>` | Select benchmark result format. |
| `-AggregatesOnly` | Request aggregate benchmark rows only. |
| `-BaselinePath <path>` | Select the comparison baseline JSON. |
| `-CandidatePath <path>` | Select the comparison candidate JSON. |
| `-RunCount <count>` | Select stress-run count. |
| `-WorkerCount <count>` | Select stress worker count. |
| `-PassThroughArgs <arguments>` | Forward arguments only where the selected declarative command permits them. |
| `-BuildBeforeRun` | Configure and build the selected project command's preset before running it. Cannot be combined with `-SkipBuild`. |
| `-BuildGame` | With `asan` or `ubsan`, also build the sanitizer-instrumented GameWIP runtime executable; tests remain enabled. |
| `-LogLevel <default\|trace\|debug\|info\|warn\|error\|fatal>` | Set the game runtime log level. Omit it or choose `default` to use the build-selected level. |
| `-InputDebug` | Enable live non-sensor Input change reports for a game command. |
| `-SensorDebug` | Enable sensor-control reports at Debug and Trace for a game command. |
| `-InputDevices` | Enable detailed Input device descriptors at Trace. |
| `-WindowEvents` | Enable per-event Window reports. |
| `-InputBackends <list>` | Select comma-separated Windows Input backends for a game command; supports `rawInput`, `hid`, `xinput`, `gameInput`, `directInput`, `windowMessages`, `precisionTouchpad`, or `none`. |
| `-SkipBuild` | Do not build prerequisites automatically; require existing usable build state and fail when it is absent. |
| `-CleanBuild` | Before `config`, `build`, `test`, or `bundle`, remove each selected preset's complete build tree and recreate it. Cannot be combined with `-SkipBuild`. |
| `-FailFast` | Stop the quality gate at the first failed check instead of aggregating independent failures. |
| `-ChangedOnly` | Restrict supported quality work to ordinary changed maintained files. A changed quality policy expands to the complete maintained scope it can affect. |
| `-ChangedFilesPath <path>` | Read changed repository paths from a JSON manifest for scoped quality checks. |
| `-FailOnFindings` | Fail an optional hygiene audit when it produces a `PROVEN` finding. Likely, informational, and centrally explained findings remain report-only. |
| `-Json` | Emit the final structured operation result as JSON. |
| `-UseCallerTemp` | Keep the caller's TEMP/TMP instead of using operation-owned helper temp. Validation and benchmark executables still scope their own fixtures beneath the active preset tree. |
| `-Preview` | Print the planned scope and perform only action-specific read-only discovery or preflight. Do not apply the requested local, tracked, machine, or remote mutation; diagnostic run logs and receipts are retained under `<storage-root>/runs/` (default `build/gamewip/runs/`). |
| `-NonInteractive` | Disable prompts. This never grants mutation consent at any risk class. |
| `-Yes` | Approve the printed mutation plan for non-interactive execution. |
| `-Quiet` | Suppress ordinary console presentation while retaining result/log data. |
| `-NoColor` | Disable color-only presentation. Status text remains explicit. |
| `-OutputMode <Summary\|Stream\|LogOnly>` | Select native-process presentation policy. `Stream` is the default, so compiler, linker, test, linter, and installer output remains visible. |

PowerShell common `-Verbose` and `-Debug` behavior remains available. Verbose
mode is the normal way to expose additional helper or native detail.

The `runtime` action and Development menu open a runtime command builder for
game executables. It lists Dev, Profile, Release, and startup-test commands.
From the command line, `run game-dev` accepts the same runtime selections:

```powershell
.\gamewip.bat run game-dev -BuildBeforeRun -LogLevel trace -InputDebug -SensorDebug -WindowEvents
```

`-BuildBeforeRun` builds even when the executable already exists. Without it,
the helper builds only when needed. `-PassThroughArgs` remains available for
other executable arguments. The menu's runtime options are declared in
`scripts/config/commands.json` under `runtimeBuilderOptions`; add an entry there
to expose another executable argument. Each executable uses its own build
preset and build-selected log-level default. Use `gamewip.bat runtime -SkipBuild`
to require an existing executable.

Menu presentation and status-color conventions are documented in @ref project_environment_setup.

## Execution model

Named operations follow the same basic lifecycle:

1. Discover the requested state.
2. Build the complete plan and preflight it before mutation.
3. Explain network, risk, and mutation scope.
4. Request consent only when required by the action's declared risk.
5. Execute with operation-scoped cancellation, process ownership, logging, and temporary storage.
6. Verify the resulting state.
7. Emit a final receipt with `passed`, `failed`, or `cancelled` status and an
   independent mutation state.

Only one setup or project-helper operation may run at a time. A second command
fails immediately with an explicit `operation-in-progress` diagnostic instead
of reading or changing partially updated tools, build trees, or retained state.

`-NonInteractive` changes prompting only. Every mutating non-interactive
command, including `local` build-tree work, still requires `-Yes` unless a
higher-level caller has already granted consent. `-Preview` never performs the
mutation.

Low-level configure, build, test, and ordinary bundle commands remain
incremental unless `-CleanBuild` is supplied. The high-level `cov`, `asan`, and
`ubsan` actions always recreate their preset trees so stale instrumentation or
runtime artifacts cannot affect the result. The `local-release-check` and
`sanitizer` bundles declare the same policy in the bundle catalog. `sanitizer`
runs AddressSanitizer and then UndefinedBehaviorSanitizer using fresh `asan` and
`ubsan` trees for the selected target. `quick` remains incremental. Fresh
recreation is limited to cataloged preset trees under the repository `build`
directory and refuses reparse points.

## Quality and tool policy

`gamewip quality check` is the local repository quality gate.
Full quality covers maintained tracked files and non-ignored untracked
first-party files, while preserving the documented generated, historical, and
third-party exclusions. Independent checks aggregate by default; use
`-FailFast` only for focused diagnosis. `gamewip quality fix` follows the
formatter and text-normalization workflow described in @ref project_static_analysis,
then runs the same gate.
`gamewip quality status` reports maintained-file quality ownership.

`gamewip quality hygiene [standard|deep|check-id]` is a separate optional
C/C++ investigation. It configures the `analyze` compilation database, runs
only the selected hygiene rules, and retains normalized evidence as
`artifacts/hygiene-report.json`. It is not part of normal builds, `quality
check`, `analyze`, AddressSanitizer, UndefinedBehaviorSanitizer, or CI. Report
mode succeeds when it finds review candidates. Add `-FailOnFindings` when a caller
intentionally wants
proven findings to fail the operation. `list` describes configured providers,
and `status` performs read-only configuration and tool discovery.

`gamewip tool ensure <id|category|all>` installs or repairs exactly the
versions already declared by the checkout and does not advance pins. `gamewip
tool update <id|all>` is the reviewed pin-advancement workflow and requires a
clean tracked tree. Its preview performs discovery, source-preserving tracked
staging, and staged validation, then reports exact registry fields and declared
live references without applying them. A current selection is a true no-op. See
@ref project_tools for the registry and provider contracts.

`gamewip deps check-updates [id|all]` checks stable release tags for pinned Git
dependencies. `gamewip deps update [id|all]` reviews and advances selected source
pins in `scripts/config/dependencies.json`, then fetches and verifies the exact
sources. It requires a clean tracked tree and consent. The cache-only `deps
prepare` action and ordinary setup updates never advance dependency pins.

## Run history

Each operation retains its owned evidence under `<storage-root>` (default
`build/gamewip`):

```text
<storage-root>/runs/<operation-id>/
  logs/
  artifacts/
  manifest.json
  summary.json
  summary.txt
```

Use `gamewip history list` for the newest 25 receipts, `gamewip history list all`
for complete history, `gamewip history show latest`, and
`gamewip history clean <selector>` to inspect or clean that owned history.

## Crash dumps

Open **Advanced > Crash dumps** to inspect the current policy, enable or disable
automatic dumps, list project dumps, analyze a dump, export one, or clean
GameWIP dumps. The helper-owned folder is
`<storage-root>/crashdumps/<platform>` (default
`build/gamewip/crashdumps/<platform>`).

On Windows, enabling requests administrator approval and configures full Windows
Error Reporting LocalDumps for the project's executable names, retaining up to
10 dumps per executable in the helper-owned folder. Windows keys LocalDumps by
executable basename, so another application using one of these names can match
the same policy. Disabling restores only the per-executable values that the
helper originally replaced; it leaves unrelated values and the global
LocalDumps policy unchanged. A global LocalDumps policy can therefore continue
to capture project crashes after the helper's per-executable policy is
disabled. Listing checks the helper folder, configured global and
per-executable LocalDumps folders, and the standard `AppData\Local\CrashDumps`
folder for Windows user profiles when no global folder is configured. Analyze
uses CDB or WinDbg command-line options to run `!analyze -v`, inspect the
exception context, and print stack frames. The complete debugger report is
retained in the current helper run's logs. Symbol lookup uses local project
build directories and Microsoft's public symbol server when network access is
available. Cleanup requests administrator approval, then removes only
recognized GameWIP dump files from discovered Windows LocalDumps folders for
all Windows user profiles, plus items in the marked helper-owned folder; it
preserves unrelated system dumps and the ownership marker. Export copies a
selected dump into the helper-owned folder. Windows LocalDumps identifies
images by executable basename, so a different application with the same
basename cannot be distinguished by the dump filename alone.

On Linux, the helper enables a soft `RLIMIT_CORE` increase only for project
executables inside the selected build tree when they are launched through the
GameWIP helper. It does not raise the hard limit or change kernel or systemd
configuration. Whether a core is retained still depends on the hard limit and
the host's `systemd-coredump` policy. `coredumpctl` is needed to list, inspect,
debug, and export systemd-managed dumps. Analyze prints `coredumpctl info`
details, then runs the configured debugger in batch mode to print every
thread's stack; older versions fall back to the interactive debugger. Exported
cores go to the helper-owned folder. Cleanup removes items inside the marked
helper-owned folder while preserving its directory and ownership marker. It
does not delete systemd-managed core files: `coredumpctl` has no safe
per-executable removal command, and vacuuming the systemd store would also
affect unrelated applications.

## Related pages

- @ref project_environment_setup
- @ref project_build
- @ref project_validation
- @ref project_static_analysis
- @ref project_benchmarking
- @ref project_repository_automation
