@page desktop_testing Testing

Desktop combines deterministic source-tree tests with opt-in desktop scenarios.
This page records what each layer proves and which platform state must be
captured when a behavior needs a real Window.

## Automated suite

The `desktop` validation module retains coverage for closed and default behavior, description validation, fixed event queues, coalescing and overflow,
sticky close intent, ownership and thread affinity, native handles and messages, controls, DPI policy, monitor, mode, color inspection, renderer integration,
fullscreen recovery, file drops, redraw, unexpected native destruction, deferred cleanup, and pump reentrancy. Focused coverage also
exercises custom cursor validation and lifetime; Clipboard validation, native round trips, transactions, timeouts, and cleanup precedence; ChildSurface
parent loss, geometry, queues, DPI, ordering, and native hosting; and DragDrop descriptions, negotiation, regions, conflicts, queues, Window loss, and
registration rollback. Dialog coverage validates one-shot file/folder, Message, Prompt, and bounded decimal-input contracts through deterministic
native-boundary fixtures. It also exercises the real modeless ProgressDialog HWND, controls, owner blocking, DPI relayout, cancellation, thread affinity,
and cleanup.

Shell coverage validates the fixed-capacity `ShellEventQueue`, FIFO sequence and overflow rules, owner-thread enforcement, reopen behavior, descriptor
validation, one-taskbar-binding enforcement, tray and notification queue borrowing, notification identity lifecycle, and deterministic native-open,
native-apply, and native-close failure/retry paths. Native shell smoke checks are capability-aware and skip when the current environment cannot
provide the corresponding taskbar, tray, or notification service.
Jump-list regression checks inspect the actual native shell-link title, description, quoted
arguments and icon location, then publish and clear a valid task under an isolated process
application identity. COM coverage isolates the uninitialized process case and separately
checks controlled implicit MTA, reused STA and rejected explicit MTA for dialogs and shell calls.
Native registration checks use isolated current-user targets to verify same-owner replacement,
exact Unicode owner identity, foreign-owner preservation, foreign and unowned executable-record
collisions, rollback after a failed write, and cleanup failure propagation with retry. They also
verify that application records expose `FriendlyAppName` and `SupportedTypes` metadata and that a
failed cleanup leaves the record available for a subsequent cleanup attempt.
They also ask Windows to enumerate the file handler for Open with and dispatch
file/URI commands to a receipt-writing child. File dispatch selects the registered
ProgID explicitly so the regression never opens a default-app chooser; URI dispatch
uses the scheme directly. Packed tray callback checks cover mouse and keyboard
activation, signed screen anchors, duplicate suppression and version restoration
after icon recreation. Clipboard fixture access has a bounded retry with native
failure diagnostics; dependent malformed-format checks run only after publication.
Contention checks hold access through a separate HWND to verify release and timeout.
The Windows standalone validation executable includes a VERSIONINFO resource with
its name, publisher and project version. Shell chooser observations use this
application identity; successful native enumeration does not prove visible chooser
discovery or a browser's protocol handoff.
An isolated owner-thread regression verifies `poll()` and `wait()` dispatch
native messages with only a tray icon or notification center open, that closing
one of several resources leaves pumping active, and that closing the last
resource restores the no-op behavior.

Process-isolated shutdown coverage uses routed child processes so failures after a suite function returns remain observable. It verifies exact zero
exit codes after a standalone color query, a normal `WM_CLOSE` and final-Window close path, owner-thread exit with retained Window state, and
DragDrop dispatcher exit with both normal and repeatedly failed native revocation. ProgressDialog child protocols cover dispatcher exit with a
surviving public object and the terminal path after injected native close failure.

Renderer-facing publication coverage checks default allocation-free owner-thread getters, enablement validation, allocation failure, idempotent stable
storage, and immediate publication. Enabled high-frequency tests cover compound coherence, DPI, scale, current monitor, presentation, visibility,
interactive state, occlusion, transactional open, close/reopen reuse, and native destruction.

Occlusion coverage distinguishes stable backend capability
(`supports(Capability::OcclusionReporting)`) from current provider state
(`Renderer::hasOcclusionProvider()`).

```powershell
cmake --preset test
cmake --build --preset test
ctest --test-dir build/native/test -R "validation.tests.desktop|validation.exports.Desktop" --output-on-failure
```

Accessibility coverage checks complete-tree validation, recursive owning copies,
retaining readers, transactional publication, generation/root rules, foreign-thread
publication, close/publication races, reopen gates, bounded FIFO/coalescing,
notification collapse, announcement locale support, native provider identity and
capacity, password redaction, control patterns, grapheme-aware text inspection,
range-pool pressure, clipped affine geometry, and concurrent provider queries.
Focused regressions check nested-grid membership independently of node storage
order, supplied selections without mutation support, absent and explicit carets,
empty degenerate-range rectangles, consistent Value/Text editability, uniform
attributes across adjacent annotations, independent overlapping emphasis, and
unsupported native Link attributes with preserved portable associations.
Host interaction regressions include a real ProgressDialog owner blocker.
A process-isolated fixture runs an MTA UIA client thread in the provider process.
It discovers the real HWND through
`IUIAutomation::ElementFromHandle`, reads names/text, and invokes a semantic child
while the owner pumps normally. These checks do not claim Narrator speech or
mixed-monitor physical observations; those are opt-in manual checks.

## Public-header isolation

Repository validation compiles each supported Desktop entry header independently:

- `desktop/types.h`
- `desktop/window/icon_types.h`
- `desktop/window/description.h`
- `desktop/window/events.h`
- `desktop/display.h`
- `desktop/display/info.h`
- `desktop/window/cursor.h`
- `desktop/window/child_surface.h`
- `desktop/accessibility.h`
- `desktop/transfer/types.h`
- `desktop/transfer/drag_drop.h`
- `desktop/transfer/clipboard.h`
- `desktop/dialogs.h`
- `desktop/window.h`
- `desktop/window/renderer_bridge.h`
- `desktop/shell.h`
- `desktop/shell/types.h`
- `desktop/shell/taskbar.h`
- `desktop/shell/tray.h`
- `desktop/shell/notifications.h`
- `desktop/shell/jump_lists.h`
- `desktop/shell/registration.h`
- `desktop/native/win32.h` on Win32

Installed-consumer validation additionally proves exact-version package discovery, `GameWIP::Desktop` linking, public dependency propagation,
internal-header exclusion, and absence of `DESKTOP_INTERNAL_TEST_HOOKS` in installed consumers.

Clipboard coverage publishes and reads strict UTF-8 including non-BMP text, Unicode nonexistent absolute paths, padded and packed RGBA8, foreign RGB
DIB, arbitrary case-insensitive registered formats, opaque bytes containing zero, and ordered multi-format payloads. Coordinated native contention
validates finite timeout behavior without an acquisition race. Hooks inject preparation, owner, access, clear, read, enumeration, selected
publication, and close failures while checking exact external mutation state. These tests intentionally replace the interactive desktop Clipboard and
clear it when the suite completes.

File/folder dialog fixtures preserve caller filter order and generate exact native wildcard patterns while covering empty filters, compound
extensions, preferred and returned filter indexes, authoritative save paths, strict UTF-8 conversion, embedded nulls, accepted/cancelled outcomes,
owner validation, COM apartment reuse and conflict, and allocation/native/result failures. Message fixtures cover every portable button set, default,
severity, dismissal, and result mapping. Prompt fixtures verify exact caller ID round trips independently from backend IDs, descriptions, defaults,
cancel semantics, radio options, details, supplemental text, checkbox state, and malformed input.

ProgressDialog coverage uses a real hidden-test HWND and native progress/cancel controls. It checks initial and live text, determinate range/rounding,
marquee transitions with retained progress, sticky cancellation, noncancelable close behavior, ownerless and overlapping-owner blocking, restoration
of pre-existing owner state, bounded event pumping, suggested DPI bounds, native destruction, close retry, class lifetime, reusable close/reopen,
foreign-thread calls, deferred destruction, and dispatcher-exit cleanup. The unexpected-destruction regression also injects a failed owner-restore
wake, verifies that an overlapping blocker remains effective, and confirms that retry restores the owner’s latest requested interaction state.

DragDrop coverage uses the public target API plus source-tree-only effect and
event-injection hooks. It validates closed/default behavior, invalid effects and
IDs, strict custom names, rejected native drops as successful cancellation,
accepted source completion, transactional region replacement, internal and
external queue ownership, movement coalescing, terminal Drop priority,
lightweight file-drop conflicts in both directions, native registration
rollback after OLE acquisition and native-target creation, explicit and Window
close retry after revocation failure, whole-chain deferred cleanup with multiple
targets, close/reopen, and normal/unexpected Window loss. Process-isolated
fixtures also cover owner-thread dispatcher exit with an active target, including
repeated revocation failure, followed by destruction of surviving public owners
on another thread. Shared transfer regressions continue through the Clipboard
native round-trip suites.

Interactive source-button release, Escape cancellation, Explorer/application
interoperability, repeated foreign `IDataObject::GetData` requests, and cross-process
custom schemas require the manual workflow in @ref desktop_manual_validation.

## Suite organization

The exhaustive Desktop validation is one scenario suite, with
responsibility-focused implementation includes for manual scenarios,
lifecycle/state, events, renderer integration, display behavior, Clipboard,
ChildSurface, DragDrop, and shell integration. Tests use public API except for approved deterministic
source-tree hooks documented by @ref desktop_test_hooks.

## Manual tests

Manual Desktop validation is opt-in from an interactive Windows desktop and
covers native presentation, custom chrome, pointer policies, cursor behavior,
file drops, taskbar/ownership behavior, DPI/fullscreen transitions, and
shell-visible state. See @ref desktop_manual_validation for the observable
scenarios and expected results.

`--desktop-manual-suite=<name>` accepts `lifecycle`, `multiple-windows`, `custom-chrome`, `layered-pointer`, `dpi`, `cursor`, `child-surface`,
`files-shell`, `files-window`, `shell`, `clipboard`, `dialogs`, `accessibility`, `drag-drop`, `fullscreen`, `borderless`, `exclusive`,
`topology`, `hdr`, and `modern`.
The `files-shell` suite also covers
visible taskbar progress and thumbnail buttons, tray activation and recursive menus, notification appearance and dismissal, Explorer file/URI
activation, and jump-list ordering. `fullscreen` retains the complete workflow;
`borderless`, `exclusive`, and `topology` isolate the display-changing portions for safer reproduction. Manual runs flush every report line and
record before/after mode-transition geometry so evidence survives a driver reset or process interruption.

When manual tests are enabled and Desktop is being configured through the project validation command builder, this selector is exposed there as well.
Use `--desktop-manual-only` only with `--manual-tests` after an automated run.
`--desktop-manual-case=<text>` selects scenario names containing the given text;
unmatched selectors fail. Focused dialog cases are `save-overwrite-dpi` and
`progress-dpi`. See @ref desktop_manual_validation for commands and fixtures.
