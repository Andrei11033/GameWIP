@page project_tools Project development tools

GameWIP keeps its project-tool policy in `scripts/config/project-tools.json`.
The registry declares providers, versions, package metadata, detection, update
capabilities, and repository references. Setup and the project helper both use
it, so adding a tool with an existing provider or adding another supported
reference means updating the registry rather than adding a separate
orchestration path.

## Provider and version policy

The supported providers are MSYS2, npm, Python, PowerShell Gallery, verified
GitHub releases and archives, WinGet, and external/manual state. Each tool's
registry entry selects its provider. Discovery checks that provider's managed
location first, then other GameWIP-managed locations and `PATH`.

Tool version requirements are declared in `project-tools.json` and mirrored here:

<!-- prettier-ignore -->
| Tool | Version | Provider |
| --- | --- | --- |
| PowerShell | 7.7.0 or newer | verified GitHub release |
| LLVM-MinGW | 20261117 | verified GitHub release |
| Zig | 0.17.1 | verified archive |
| Ruff | 0.17.6 | verified GitHub release |
| Gersemi | 0.29.2 | verified GitHub release |
| yamllint | 1.38.0 | Python |
| ESLint | 10.16.0 | npm |
| Prettier | 3.10.1 | npm |
| markdownlint-cli2 | 0.24.2 | npm |
| PSScriptAnalyzer | 1.25.0 | PowerShell Gallery |
| actionlint | 1.7.12 | verified GitHub release |
| jsonschema | 4.26.0 | Python (minimum) |
| pypdf | 5.4.0 | Python |

`exact` pins version-sensitive tools. `minimum` accepts the declared version or
newer. `managed` lets the owning package manager select a compatible version.
`informational` reports externally owned state without taking over its updates.

CMake is a `minimum` tool and its registry version must equal the root
`cmake_minimum_required()` value. Newer CMake release lines are accepted.

MSYS2 package requirements come from provider metadata in
`project-tools.json`, including UCRT64 and CLANG64 companion packages and
package-only dependencies. Gersemi uses verified upstream release assets rather
than the MSYS2 Python environment because Python-extension ABI differences can
otherwise force source builds on Windows. The registry owns the upstream tag,
platform asset names, and SHA-256 digests. `scripts/setup/config/setup.json`
owns setup-action metadata and the IDs needed to bootstrap a provider host.

On Windows, the Python provider uses MSYS2 UCRT64 Python. GameWIP creates its
managed environment under `<managed-tools-root>/python` with MSYS2 system
packages visible, so native Windows CPython is not required. Ruff uses verified
upstream binaries on Windows and Linux; Python tools use the managed environment.
When a Python package has no compatible MSYS2 build, its registry entry can
select a native package for Windows while Linux continues to use pip.

The VS Code workspace discovers the default Python environment under
`build/gamewip/tools/managed/python` after setup creates it and uses the shared
Ruff configuration. `.vscode/extensions.json` recommends the Python, Python
Environments, Pylance, and Ruff extensions. If a root override selects another
environment, choose it with **Python: Select Interpreter**. The helper remains
responsible for pinned command-line tools.

Git and GitHub CLI are host tools managed by WinGet on Windows, so their
installation paths and package state are outside the checkout. Setup reuses
compatible installations and asks before installing a missing tool. Their
sign-in state is not managed by setup.

## Persistent tool ownership

MSYS2 defaults to `build/gamewip/tools/msys2`; a new install is extracted from
the official base archive there, and pacman-owned files remain in the standard
`usr`, `ucrt64`, and `clang64` trees. Setup checks common Windows install
locations and asks before reusing a discovered installation. Set
`GAMEWIP_MSYS2_ROOT` to select one directly. GameWIP never copies unmanaged
binaries into those package-manager directories. The managed-tools root may be
a direct `GameWIPTools` child of the MSYS2 root to reuse the previous layout.

Tools managed directly by GameWIP default to:

```text
build/gamewip/tools/managed/
  bin/
  tools/
    powershell/
  npm/
  python/
```

Versioned directory archives live under `tools/<tool>/<version>` and expose
their declared binary directory to tool discovery. LLVM-MinGW supplies the
Windows AMD64 and ARM64 targets; Zig supplies Linux AMD64 and ARM64 targets from
Windows or Linux. Matching system Zig versions are reused. Target selection and
compiler setup are documented in @ref project_build.

Set `GAMEWIP_MANAGED_TOOLS_ROOT` to another directory under `build/` or to an
existing installation. New managed roots stay under `build/`. When GameWIP
creates this tree it writes `.gamewip-managed.json` inside it.
Ownership markers must be regular files; symlinked markers do not prove ownership.
An existing non-empty tree without valid ownership proof must never be silently
adopted or recursively removed.
Interactive setup may show its top-level contents and ask whether the user
wants to adopt it, with No as the default. Adopted ownership is recorded
separately from setup-created ownership. Noninteractive setup remains
fail-closed, and `setup.bat check` reports missing ownership proof without
changing it.

`<msys2-root>/.gamewip-managed.json` is a different marker. It records proven
GameWIP ownership of the MSYS2 installation itself when setup created it.
Ownership evidence never bypasses recursive-deletion path safety. Setup still
preserves the MSYS2 root for manual review because users can add files or
packages after installation.

## Tool commands

`gamewip.bat tool list` and `gamewip.bat tool status` are offline. `list` reports
registry policy. `status` reports the selected executable/module, required and
installed versions, compatibility, provider dependencies, and additional
discovered copies. The shared checker used by status, setup, tool installation,
and quality validates the same declared tool and dependency state. Selection follows
a fixed order: the declared managed provider location wins on the Windows
development environment, followed by other GameWIP-managed locations and then
`PATH`. A repository-owned executable participates only when the registry
explicitly declares its repository path.

`gamewip.bat tool check-updates` is online and read-only. It resolves
all requested latest versions, including versioned provider dependencies,
without changing tracked files or installed software.
It also checks Zig's stable archive index, Unicode's latest UCD marker, and
MSYS2's cached package database. The MSYS2 result may be stale; `setup.bat update`
refreshes the databases and applies the full rolling upgrade.

`gamewip.bat tool update <id|all>` discovers upstream state and builds the plan
before persistent mutation. `-Preview` runs discovery, planning, tracked
staging, and staged validation, then prints exact registry fields and declared
references without applying tracked or machine changes. A real update requires
a clean tracked tree, requests consent for that validated plan, applies it,
verifies the planned declaration, and runs `quality check`.

Git source dependencies such as Tracy and Google Benchmark use a separate
reviewed flow: `gamewip.bat deps check-updates` inspects stable release tags,
and `gamewip.bat deps update <id|all>` advances their exact commit pins and
prepares the verified source cache. The project-tool updater does not modify
`scripts/config/dependencies.json`.

Interactive multi-selection stages all selected tools together and writes shared
files once. It does not start a new update against the dirty tree produced by an
earlier selected tool.

Reference behavior comes entirely from each declaration:

- `path` records an informational association and is never rewritten.
- `text` is a live exact-text reference. Its `pattern` is a literal template,
  not a regular expression, and contains exactly one `{version}` token.
- `cmakeMinimum` is a live semantic CMake minimum-version reference.

Live references expect one occurrence by default and fail closed when the
declared count does not match. Several updates that target one file are composed
in staged content, then the file is written once. Historical documents remain
unchanged because they use informational `path` references; no directory name
has special behavior.

Registry updates use compare-and-set mutations. Each exact JSON string target
includes its expected old value and planned new value. The source-preserving
mutator replaces only those scalar tokens, leaving property order, tool and
dependency order, whitespace, escapes, and unrelated Unicode unchanged.
Repository-owned configuration and reference text is read as strict UTF-8.
Malformed input fails, and writes remain UTF-8 without a byte-order mark.

Provider adapters own provider-specific queries, installation, and validation.
The shared engine owns directory replacement and rollback, discovery, planning,
staging, preview, consent, application, verification, formatting, and quality. Verified GitHub-release
providers checksum candidates before replacement. Single-executable releases
use managed shims; directory archives install versioned tool trees. Both attempt to
restore the previous managed state if replacement fails; restoration errors are reported.
PowerShell Gallery modules use the same directory replacement mechanism.
If every selected declaration
and installation is current, the update is a true no-op: it neither stages
tracked files nor reinstalls an identical tool. The command never commits or
pushes.
Archive-index updates advance the exact pin and all declared archive names and
checksums together. Unicode data uses the dedicated `unicode verify` and
`unicode regenerate` workflow.

`setup.bat update` has a different role. It performs the MSYS2 `pacman -Syu`
environment update, updates other compatible package-manager software and
integrations, and restores compliance with versions already declared by the
checkout. It does not advance exact project pins. Use **Tools and environment**
in the interactive project menu for tool status, check, and update workflows;
use **Quality** for quality and formatting.

## Repository-local mutable storage

All helper-owned mutable repository data defaults to the configured storage
root (`build/gamewip/`):

```text
<storage-root>/
  cache/
  state/
  temp/
  runs/
```

`cache/` contains reproducible data. `state/` is advisory and never sole
ownership evidence. `check` reports incomplete or unreadable setup state without
writing; confirmed repair and setup actions normalize recoverable fields or
rebuild it. `temp/<operation-id>/` is operation-owned and
marked with the owning process identity. Stale cleanup removes an old directory
only when GameWIP ownership is valid and the recorded owner is confirmed
inactive; active, malformed, or ambiguous ownership is preserved. `runs/`
retains logs, manifests, summaries, and artifacts.

`GAMEWIP_STORAGE_ROOT` can move this tree beneath the checkout's `build/`
directory. The managed-root variables can select existing installations outside
it; setup asks before reusing a discovered external installation.

Deleting caches, advisory state, temporary data, or run history is a supported
recovery operation. The default managed tool roots also live under `build/`, so
deleting them requires setup to reinstall those tools or the root variables to
point to existing installations. Doctor, status, quality, and setup recreate the
directories they need.

## Quality configuration

Explicit formatter and linter policy is grouped under `config/quality/`:

- `ruff.toml`
- `eslint.config.js`
- `prettier.json` and `prettier.ignore`
- `gersemi.yml`
- `yamllint.yml`
- `markdownlint-cli2.jsonc`
- `psscriptanalyzer.psd1`
- `file-ownership.json`
- `hygiene.json`

The project helper passes these paths explicitly, so their location is not a
hidden discovery dependency. `.clang-format`, `.clang-tidy`, and
`.editorconfig` intentionally remain at repository root because editor and tool
upward discovery is useful for C++ and basic text settings.

`hygiene.json` declares optional audit profiles, provider-backed checks,
confidence levels, and reviewed explanations. Providers may use clang-tidy rules
or compiler warning flags such as `-Wunreachable-code`; the selected provider
owns how each rule is executed and normalized. Schema and semantic validation
reject duplicate IDs and unknown references. The registry does not change the
required repository quality gate or the root `.clang-tidy` policy.

The ownership registry gives every maintained worktree file one quality policy.
Full quality includes tracked files and non-ignored untracked first-party files,
so new project files can be checked and formatted before they are staged.
Language and structured-data sources use their declared formatter and parser or
linter. Tool-owned metadata such as `CODEOWNERS` and `prettier.ignore` is not
reformatted, but remains subject to its owning tool, repository checks, and
generic text rules. Windows manifests are parsed as XML and validated again by
resource compilation. Generated, third-party, historical, and binary artifacts
stay outside maintained formatting through explicit policy boundaries.

`gamewip quality check` performs deterministic format checks, language linters,
schema and semantic validation, workflow validation, documentation checks, and
link validation. `fix` follows the formatter and text-normalization workflow
described in @ref project_static_analysis, then executes the same check. It does
not rewrite prose, workflow behavior, or semantic CMake policy.

## Troubleshooting

Use `gamewip tool status` to inspect tool selection and competing
copies. Use `gamewip ready` to verify the complete declared development
environment. Run the setup helper's `repair` action when provider-owned
software is missing or incompatible (`setup.bat repair` on Windows or
`bash ./setup.sh repair` on Linux).

If setup state is incomplete or unreadable, `check` reports it without writing.
`repair` and other confirmed setup actions normalize recoverable fields or
rebuild the state file. Unknown external resources remain preserved. If an
existing `GameWIPTools` tree has no ownership marker, review it manually
instead of forcing uninstall.

Managed tools default under `build/gamewip`; set the root variables to reuse
existing installations. Unmanaged files do not belong in pacman-owned `bin`
directories, and advisory state is not durable ownership evidence.
