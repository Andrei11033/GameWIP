@page input_library Input

`GameWIP::Input` owns the platform-neutral input contract used to discover
devices, capture frame-based observations, and expose raw controls without
assigning application actions or bindings. It is a low-level device library:
the action layer decides how control values become gameplay behavior.

## How the library is organized

`System` owns one capture session and publishes the current device descriptors,
input events, and reusable frame results. The optional `InputDesktop` component
provides `Input::Attachment` to connect that session to one or more existing
owner-thread `Desktop::Window` objects. Every attached window has a transient
surface identity on its events and frame state; device-wide events remain
unscoped. Synthetic input is available through an
explicit test and tooling interface, while standard identifiers cover the
stable keyboard, mouse, and controller controls that applications may preassign.

`System::open()` starts selected providers that do not need a window. An
`Input::Attachment` starts the window-bound providers and delivers window
messages. `System::backends()` reports both groups; `Attachment::backends()`
reports only the providers owned by that attachment.

## Backend modules

Input is the portable orchestrator for provider modules under
`engine/input/backends/<backend>/`. Each module owns its platform selection,
conflict priorities, lifecycle callbacks, state declarations, and native
translation code. The shared `engine/input/backends/backend.h` contract
describes the provider operations that the core can request. The
`engine/input/platform/` tree contains shared attachment and message
coordination, not provider-specific acquisition or decoding.

At configure time, CMake discovers backend folders in sorted order and adds
only the implementation matching `GAMEWIP_PLATFORM_ID`. It generates a
compiled catalog with entries for both available and unavailable modules.
Runtime code does not scan directories or load plugins. The unset
`Configuration::enabledBackends` selects every available provider; a set list
selects only the listed providers. `System::backends()` reports disabled and
unavailable entries as well, so callers can inspect why a provider was not
started. Window-bound providers still require `Input::Attachment`.

To add a provider, add its backend folder, module `CMakeLists.txt`, field
priorities, and platform implementation. The module registers its lifecycle and
capture/message callbacks with the common contract. Providers publish values
after their native translation; raw report bytes and parsed HID fields are
retained only when raw capture or a decoder requests them. The portable core
groups sources and controls by reported identity and uses declared priorities;
it does not contain device-specific grouping rules.

`System::close()` may return a provider shutdown error. In that case the session
remains open in a closing state, and further capture or metadata operations are
rejected. Call `close()` again to retry native cleanup. `isOpen()` remains true
until all provider resources are released; `ownedByCurrentThread()` is false
while cleanup is pending.

When a session closes successfully, Input releases its session-owned device,
event, descriptor, decoder-scratch, and diagnostic storage. Decoder registrations
remain attached to the `System` so it can be opened again. Enabled frame channels
reuse their buffers across captures for runtime efficiency, while disabled
optional channels release their storage. Frames are caller-owned, so their enabled
channel buffers live as long as each `Frame` object.

## Consumer manual

- @subpage input_quick_start - Open a session, attach a platform source,
  capture frames, discover devices, and inspect controls.
- @subpage input_window_surfaces - Attach multiple Desktop windows and route
  surface-bound and device-wide observations.
- @subpage input_decoders - Register optional device decoders.
- @subpage input_troubleshooting - Diagnose backend, window attachment, and
  surface-routing issues.

## Generated API reference

Use `input/input.h` for the umbrella API, @ref GameWIP::Input::System for
session ownership, and @ref GameWIP::Input::Types for device, event, frame, and
control values. Standard identifiers and lookup helpers live under
@ref GameWIP::Input::Standard and @ref GameWIP::Input::Query.

## Key behavior

- Input reports device observations and control values; it does not create
  actions, bindings, or user settings.
- Input does not impose a fixed maximum number of devices or descriptor
  controls. GameInput, HID, Raw Input, and Precision Touchpad storage grows to
  match native discovery and descriptor data. Native API capabilities still
  apply, including XInput's four controller slots. HID report-size and pending
  work-queue bounds remain in place to limit transient memory use.
- `DeviceInfo::name` preserves the backend-reported name and may be empty when
  it is unknown. Applications can choose their own presentation fallback.
- Device and element identities are scoped to the current open session.
- A logical device may group confidently matched backend sources. Identified
  Boolean controls combine active sources, and `Frame::events()` reports their
  aggregate edges once per logical device and canonical identity. A
  `ControlInvalidated` event reports when the final valid source disappears,
  even if the control was already inactive. Identified
  numeric controls select the valid source with the highest backend value
  priority; backend registration order breaks ties. Relative values use that
  source's accumulated frame delta and are never summed across backends. Standard
  identities take precedence; otherwise, the full HID identity is used. This
  matching is independent of backend kind. Controls with incompatible
  reporting modes remain separate logical states. The selected source supplies
  the value representation and its descriptor metadata.
- `Frame::events()` is the default change stream. Aggregate `wasPressed`,
  `wasReleased`, and transition-count queries use those events and do not need a
  state snapshot. `Frame::controlStates()` exposes current identified-control
  state only when `Configuration::captureControlStates` is enabled; it is off by
  default. Held-state queries such as `isDown(StandardId)` also require it.
  Semantic StandardId queries without a device match across logical devices;
  pass a DeviceId to scope a query. Generic StandardIds are device-local and
  require a DeviceId.
- `Frame::deviceStates()` and `Frame::devices()` expose a compact device
  inventory and are enabled by default. Set
  `Configuration::captureDeviceStates` to false to omit that copy. Full
  per-source `Frame::states()` and `Frame::sourceEvents()` are opt-in through
  `Configuration::captureSourceDetails`. Element and component helpers that use
  `ElementId` also require source details. An invalidation that does not change
  logical device state is visible through `sourceEvents()` when enabled.
- Numeric relative values accumulate for the current frame. Relative Boolean
  values retain their latest report sample across frames so Input can expose
  observed bit transitions without treating them as held states. `isDown()` is
  for absolute Boolean state; relative Boolean transitions are available from
  element events and transition helpers. Input does not infer a usage-specific
  action such as toggle or one-shot from the HID usage.
- Controls outside the standard vocabulary remain discoverable through their
  device descriptors and HID identities. Matching uses the standard or full HID
  identity, never the control's display label. Controls without a shared
  identity remain source-specific.
- Device categories are optional and multi-valued. `Mouse` identifies
  mouse-style controls, while `Pointer` identifies an absolute pointer-position
  source; a device can report both. Input does not infer a category when
  backends and decoders leave it unknown.
- Control categories are optional binding hints such as `Key`, `Button`,
  `Axis`, `Hat`, `Touch`, `Wheel`, and `Sensor`. They may be combined and do not
  change control identity or value semantics. Backends and decoders supply the
  categories they know; Input does not drop or filter controls based on these
  categories. An Action capture or runtime can use them as an explicit filter.
  The optional HID Controls decoder assigns device-local
  numbered controls through the existing `StandardId` field, for example
  `Standard::Generic::axis(1)` or `Standard::Generic::button(2)`. Resolve them
  with `Query::findStandard` scoped to a device. Use
  `Standard::Generic::displayName` to show a label such as `Axis 1 — X Axis`;
  the descriptor's original name and HID identity remain available.
- `ElementInfo::controlKind` is a generic binding class, separate from
  `ValueKind` and device categories. Input infers Button from Key/Button,
  Axis from Axis/Slider/Dial/Wheel, Switch from Switch, and HatSwitch from Hat.
  Conflicts and unclassified categories remain Unknown; value representation
  alone is not used to guess the class. `ElementSelector::controlKind` and
  `DeviceSelector` support generic filtering without changing discovery.
- Backend labels use fixed field-specific priorities; registration order breaks
  ties. Input does not judge whether a label looks generic. An optional decoder
  `displayName` remains separate from the backend-reported device name. Frames
  capture a compact `DeviceState` inventory by default;
  `Frame::devices(category)` is a lazy, allocation-free view that requires every
  requested category bit. Use `System::devices()` for full device names,
  sources, and control descriptors.
- Logical absolute numeric values use `double` scalar/vector alternatives when
  their descriptor declares a supported range transform. Unipolar values map
  to `[0, 1]`; bipolar values map around the declared neutral to `[-1, 1]`.
  Values already marked `NormalizedByBackend` retain their numeric value in
  that normalized presentation. Relative deltas, physical measurements,
  pixels, and values without a usable transform retain their source scale.
  Explicit transforms may be used for nonphysical units such as counts. The
  descriptor continues to retain the source range and unit. `Frame::states()`
  exposes current source-scale state, and `Frame::sourceEvents()` preserves
  individual source reports, only when `Configuration::captureSourceDetails`
  is enabled.
- `Values::component` returns an available numeric component in its original
  scalar type. Spatial position components precede orientation components;
  invalid spatial parts, Boolean values, and out-of-range indices have no component.
- `Standard::controlName` provides static English labels for recognized standard
  controls. Consumers can add their own prefixes or substitute presentation;
  device-local Generic identities retain their separate naming API.
- Decoder-authored elements identify their author with a compact
  `ElementInfo::decoder`; use `System::decoderName` to resolve its registered name.
- Backend status describes whether each provider is disabled, enabled,
  unavailable, awaiting attachment, or failed to initialize. Runtime failures do
  not by themselves change provider availability; `System::backendFailures()`
  reports their backend, status, context, occurrence count, and whether an
  active fallback still supplies the affected input reports. `System::health()`
  retains the total and counts details omitted by the bounded query.
- The Win32 HID provider consumes asynchronous snapshots from HIDDevice. System
  discovery, interface opens, and descriptor preparation run off the Input
  capture thread. Input publishes a device only after setup completes; the frame
  path applies ready descriptors and reads available reports. When selected, its
  attached-window Raw Input route supplies reports for interfaces Windows will
  not open directly; the HID library parses the descriptor and report bytes for
  either route. A failed direct open is marked recovered when the active Raw
  Input route still supplies that interface's input reports. A
  device-disconnected read failure remains a disconnect and is not classified
  as recovered. While that route is being prepared, Input retains up to 2048
  reports with a combined payload limit of 16 MiB and a per-report limit of 64 KiB, preserving their arrival
  order across devices; overflow marks the capture interval incomplete. Each
  attached-window Raw Input packet is limited to 8 MiB. Larger packets are
  rejected and mark the capture interval incomplete. This does not enable the
  separate Raw Input keyboard/mouse backend.
- The optional Win32 Precision Touchpad backend receives the two-finger gesture
  pointer messages Windows exposes to touchpad-capable windows. It reports the
  contacts and positions carried by those messages, and leaves them available
  to the Desktop window procedure. Raw HID reports, including single-finger
  contact data, remain the responsibility of the independent HID backend. The
  Precision Touchpad backend is unavailable when the Windows APIs are absent.
- Captured frames report dropped Input events separately from backend
  observations lost before event publication. Dropped or invalid reports and
  failed active capture mark the interval discontinuous; backend initialization
  and inaccessible-device failures remain available through backend diagnostics.
- Fallible operations use the shared `Status::Types::Result` contract.

## Dependency boundary

Input's portable API is independent of Desktop, Action, WindowManager, Renderer, UI, and the game executable.
The optional Desktop attachment owns the connection between a Desktop window
and Input's platform backend; it does not own the window or application action policy.

The Desktop attachment is a separate integration component that links Input and
Desktop. Its platform contract isolates native window-to-input translation.
OpenXR supplies an independent input source and will need a separate provider;
it will not attach through a Desktop window or the device-decoder path.
