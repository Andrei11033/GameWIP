@page project_structure Project structure and runtime flow

GameWIP is organized around reusable C++ libraries, project-level build
infrastructure, validation tooling, generated documentation, and a small
executable shell. The project owns composition and runtime policy. Reusable
libraries own their public contracts, implementations, platform backends,
package boundaries, validation coverage, and manuals.

Use this map to decide where code and documentation belong and which dependency
directions are valid. It shows the system-level relationships. Library manuals
and workflow pages describe the behavior inside each area.

## Repository map

| Path | Ownership |
| --- | --- |
| `foundation/` | Internal Base mechanisms and low-level reusable libraries such as HID, Unicode, IO, FileSystem, and Terminal. |
| `tools/` | Diagnostics, assertions, logging, validation support, and development tooling libraries. |
| `engine/` | The maintained Desktop, Input, Action, and WindowManager libraries, plus retained engine reference code. See the engine section below for build status. |
| `game/` | Executable entry point, runtime facade, startup validation wiring, validation runners, and game-facing integration. |
| `cmake/` | Repository-wide build, platform, validation, coverage, documentation, packaging, and analysis helpers. |
| `scripts/lib/` | Shared PowerShell helper libraries used by the project and setup commands. |
| `scripts/platform/<platform>/` | Host-specific shell bootstrap shared by project and setup entry points. |
| `scripts/setup/lib/` | Shared setup orchestration, inventory, and editor integration. |
| `scripts/setup/platform/<platform>/` | Host-specific setup providers and uninstall operations. |
| `external/` | CMake integration for optional FetchContent dependencies. |
| `config/quality/` | Explicit formatter and linter policy consumed by the project quality helper. |
| `docs/doxygen/` | Doxygen sources for the project manual pages. |
| `docs/` | Vision, roadmap, decisions, versioning, and contributor workflow records. |
| `.github/` | Pull-request policy, CI, documentation publishing, and repository automation. |
| `<storage-root>/cache/dependencies/` (default `build/gamewip/cache/dependencies/`) | Setup-managed locked third-party dependency sources. |

Build output belongs under the build directories selected by CMake presets.

## Dependency direction

The reusable dependency relationships are:

```text
Base (internal mechanisms only)
  -> selected library implementations

Unicode
  -> IO
  -> Terminal

Unicode
  -> TestSupport

IO
  -> FileSystem
  -> Terminal

IO + FileSystem
  -> Desktop

Status + Unicode + HIDDevice
  -> Input

Input + Desktop
  -> InputDesktop

Desktop + Input + Action + Status + InputDesktop (optional)
  -> WindowManager

IO + FileSystem + Terminal
  -> Logger

Logger
  -> Assert runtime

TestSupport
  -> validation modules

Reusable libraries + optional validation modules
  -> GameWIP executable
```

An arrow points from a dependency to the library that consumes it. Lower-level
libraries must not depend on the game executable, runtime facade, validation
runner, or benchmark runner.

Input offers portable device capture and an optional Desktop attachment. The
Input library target has no Desktop dependency; `Input::Attachment` is provided
by the optional `InputDesktop` component, which uses each platform's native
window and message facilities internally.

Unicode has no dependency on another reusable GameWIP library. It owns
platform-neutral scalar, encoding, conversion, and grapheme algorithms without
taking on filesystem-path, terminal, rendering, or editing policy. Its
implementation may use narrow internal Base mechanisms such as checked
arithmetic without exposing Base through the installed package. IO uses Unicode
only for strict text-boundary validation, while its byte primitives remain
encoding-agnostic.

## Internal foundation infrastructure

@ref internal_base documents the source-tree-only `GameWIP::Base` target. Base
shares checked arithmetic and typed Win32 procedure lookup without owning
Unicode, logging, errors, filesystem, window, cursor, DPI, time, or simulation
policy. It is neither installed nor listed as a supported consumer library. An
installed target that exposes Base is invalid.

TestSupport is a standalone validation library and installed package. It may use
Unicode privately for its documented UTF-8 boundary contracts, but it must not
acquire IO, FileSystem, Terminal, Desktop, Logger, Assert, engine, or other
higher-level GameWIP dependencies. Validation modules depend on TestSupport, not
the reverse. This keeps `find_package(TestSupport)` independently usable and
keeps its portable result contracts free of unrelated higher-level dependencies.

## Engine libraries and reference code

Desktop, Input, Action, and WindowManager are maintained engine libraries with
documented public APIs. WindowManager composes those libraries while leaving
runtime-loop and renderer policy to the application. Older engine files may
remain as reference code when they are excluded from normal builds.

Validation code may use libraries and approved internal hooks. Installed
consumers must not see internal headers, test-hook headers, source-tree-only
helper targets, or validation-only internal compile definitions.

## Library ownership

Each reusable library owns:

- Public headers and namespace.
- Public CMake target and package boundary.
- Core implementation and internal headers.
- Platform backend contract and backend sources.
- Correctness tests and benchmark coverage, when applicable.
- The library manual, public API guide, examples, testing guide, troubleshooting
  notes, and approved test-hook docs, when applicable.

A reusable library must not require the game executable to compile, test, install, or be consumed from a clean external CMake project.

## Library folder roles

This is the authoritative guide to library folder ownership. The layout is
selective: add a folder only when the library has that responsibility. Do not
add empty source folders or placeholder backends.

| Folder | Use |
| --- | --- |
| Library root | Public headers and `CMakeLists.txt` for target, package setup, dependencies, and docs registration. |
| `core/` | Portable implementation. Its `CMakeLists.txt` registers files; omit it for header-only libraries. |
| `internal/` | Private contracts, state, and declarations shared by implementation files. |
| `internal/helpers/` | Shared private helper implementations. Keep declarations in the parent `internal/` folder. |
| `platform/` | Private platform contract and selection for a library's platform backend; no native implementation. |
| `platform/<platform-id>/` | Platform implementation and dependencies for that backend. Its `CMakeLists.txt` registers them. |
| `platform/<platform-id>/internal/` | Private contracts and state shared within that platform implementation. |
| `platform/<platform-id>/internal/helpers/` | Shared platform helpers. Keep declarations in its `internal/` folder. |
| `backends/<backend>/` | A self-contained Input provider module with its policy, lifecycle, state, and platform implementation folders. |
| `backends/<backend>/<platform-id>/` | Native implementation for one Input provider. The backend catalog discovers each module at configure time. |
| `native/` | Public inter-library connectors that deliberately expose native handles or messages. |
| `detail/` | Header-only support required by installed templates or macros; installed when needed, unsupported API. |
| `cmake/` | Library-local CMake modules and package templates. |
| `docs/` | Library manuals and API guidance registered for generated docs. |
| `tools/` | Library maintenance scripts and generators, not part of ordinary use. |

Every CMake-managed source or header folder owns a `CMakeLists.txt` that
registers its files. Most platform-aware reusable libraries keep their portable
backend contract in `platform/backend.h`; larger contracts may split into
focused headers included by that entry point. Input is an intentional
module-oriented exception: `input/backends/backend.h` defines the common
provider contract, and each `input/backends/<backend>/` module owns its policy,
lifecycle, state, and available `win32/`, `linux/`, or `macos/` implementation.
The Input CMake catalog discovers module folders at configure time and compiles
a deterministic registry containing both available and unavailable modules;
runtime code does not scan folders or load providers dynamically. Input's
`input/platform/` contains only the shared platform attachment facade and its
coordination helpers. Keep native provider operations inside their modules.

A backend catalog may include a CMake-only module declaration when that provider
has no implementation for the current platform. This records its unsupported
status in the compiled registry; it is not an empty source folder or a
placeholder platform implementation. The library root owns target and package
setup. Docs, package templates, and maintenance scripts do not need
source-registration files. Public headers may include a named platform adapter
when that boundary is part of the public API; keep its native implementation
under the owning module or `platform/<platform-id>/`, as appropriate.
Correctness tests and benchmarks belong under `game/validation/`, not inside a
library.

Some libraries use only part of this layout. Base is a header-only,
source-tree support target. Its optional Win32 dynamic-library helper has no
portable operation contract and stays under `platform/win32/`. IO and Unicode
have no platform backend.
Logger's `detail/` headers are an exception to the usual private-header
boundary: public templates include them, so they must be installed for those
templates to compile, but their names and contents remain unsupported.

## Source organization

Files are organized by responsibility. Public, implementation, internal, and
validation boundaries address different concerns, so their layouts do not have
to mirror one another.

- `Library::Types` organizes public concepts. Real conceptual families may live
  under `Types::<Domain>`, while shared or core types remain directly under
  `Types`.
- Public headers organize what consumers need to include and which public
  concepts have independent ownership. A header does not need to be split only
  because it has become long.
- `.cpp` files organize implementation responsibility. Split a translation unit
  when a coherent subsystem can be owned, maintained, and built independently
  without creating a broad private API just to move lines around.
- Shared private contracts belong in `internal/` headers. Put helpers shared by
  multiple translation units in `internal/helpers/`; keep file-local helpers
  with their owning core or platform implementation. Add a private header for
  a shared contract or clear private subsystem, not only to shorten a source
  file. Avoid catch-all helper files.
- Name implementation files for their responsibility. Omit a repeated library
  or platform prefix when the parent directory already identifies it. Root
  public umbrella headers may use the library name for discoverability.
- Use `.inl` only for focused test fragments under `game/validation/`.
  Implementations belong in `.cpp` files.
- Correctness-test sources organize behavioral domains inside one logical
  module. A module may use focused private case fragments or several focused
  case translation units while retaining one registration, options interface,
  and reporting contract. Choose the form that avoids duplicated fixtures and
  artificial private interfaces.

There is no line-count or file-size quota. Size can signal unclear ownership,
but it is not an automatic reason to split a file. Prefer a small number of
coherent responsibility files over mechanical one-type or one-function
decomposition. A maintainer should be able to identify where behavior belongs
without searching a monolithic translation unit.

A library target's `STATIC` or `SHARED` form follows runtime ownership, ABI, and
process-coordination requirements, not repository symmetry. Use a shared
runtime when the contract requires process-wide coordination to be unique across
consuming modules. Do not convert otherwise independent libraries to shared form
just to make neighboring targets look alike.

## Public and internal boundaries

Installation exports only the public header set and any generated shared-library
export headers required by the package.

Private implementation uses the library's `Internal` namespace. Backend
contracts use its sibling `Platform` namespace; test hooks use
`Internal::TestHooks`.

These are not consumer API:

- Internal headers.
- Platform backend headers.
- Test-hook headers.
- Validation-only helpers.
- Private `Internal` implementation helpers.
- Backend-native handles and platform-specific types.
- Source-tree-only CMake helpers.

An intentional native interoperability header may expose the handles and types
required by its documented connector API.

Public manuals document supported contracts, not internal namespaces.
Maintainer documentation may name them when explaining implementation
boundaries, validation hooks, or backend contracts.

## Installed-package boundary

A library is standalone at the installed-package boundary when a clean external
CMake project can use it through `find_package()` and the canonical imported
target without source-tree paths or game executable dependencies.

In this pre-1.0 repository, standalone libraries may still share repository CMake
helpers, the root project version, platform-selection logic, validation
infrastructure, and documentation infrastructure.

`GameWIP::` imported targets mark project ownership. They do not imply
game-runtime coupling.

Package rules are documented in @ref project_library_compatibility.

## Platform backend boundary

Platform-specific implementation belongs under `platform/<platform-id>/` and
implements the owning library's `Platform` contract. Backend file layout,
native error translation, Unicode and path behavior, cleanup rules, and
test-hook restrictions are documented in @ref project_platform_backend_contract.

## Validation ownership

Validation code belongs under `game/validation/`.

Correctness tests live under:

```text
game/validation/tests/<module>/
game/validation/tests/<module>/platform/<platform>/
```

Keep platform-specific test sources with their owning module. Each module's
`platform/CMakeLists.txt` selects its backend and
`platform/<platform>/CMakeLists.txt` registers its sources. Shared validation
helpers belong under `game/validation/tests/platform/<platform>/`.

Benchmarks live under:

```text
game/validation/benchmarks/<module>/
```

The validation runner owns command-line behavior, module selection, report
generation, manual checks, child-process scenarios, and aggregate exit-code
policy. Individual modules own their test cases and module-specific options.

See @ref project_validation, @ref project_testing, and @ref project_benchmarking.

## Executable integration

The `game/` tree owns executable composition, startup validation wiring,
standalone validation runners, and the runtime facade. `main.cpp` must remain a
small process entry point that delegates runtime work through
`GameWIP::Game::run()`.

Executable layout, startup sequencing, generated version metadata, and
source-comment expectations for `game/` files are documented in @ref
project_game_executable.

## Documentation ownership

Generated workflow and contract pages are owned by `docs/doxygen/`. Product
planning and policy records are owned by `docs/`. Library manuals are owned by
each library's `docs/` directory.

See @ref project_documentation and @ref project_planning.

## Related pages

- @ref project_build
- @ref project_game_executable
- @ref project_testing
- @ref project_validation
- @ref project_extending
- @ref project_documentation
- @ref project_library_compatibility
- @ref project_platform_backend_contract
- @ref project_planning
