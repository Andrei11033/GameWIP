@page action_library Action

`GameWIP::Action` turns Input observations into named game actions. It owns
action definitions, editable binding profiles, context state, and frame
evaluation. It does not own Input, capture frames, write profile files, or
decide what an action does in the game.

## Basic flow

1. Define contexts, actions, callbacks, and programmer-authored bindings
   in an `Action::MapDefinition`.
2. Create an immutable `Action::Map` and an editable `Action::Profile`.
3. Create an `Action::Processor` with that map and profile.
4. After Input captures a frame, pass it and the current device descriptors to
   `Processor::update()`. Use the scoped overload when a processor belongs to a
   particular window.
5. Save or load portable profile definitions in the game's configuration layer
   with `Profile::data()` and `Map::makeProfile()`.

The processor uses `Frame::events()` and the descriptors supplied to
`update()`. Event-driven processing does not require optional Input snapshots.
Enable `Input::Types::Configuration::captureControlStates` when the processor
must initialize or recover absolute values after a profile change, descriptor
change, or incomplete frame. The runtime enables this option. Controls without
a logical identity need `captureSourceDetails` for the same recovery path.
Call `wantsTextInput()` to learn whether an active Text binding needs text
events; the caller enables or disables text capture through Input.

When a profile edit changes a binding, the processor resolves it and samples
the latest available absolute Input state immediately. Device connection or
descriptor changes and incomplete frames also trigger resynchronization. A held
Boolean control updates the action's active value without synthesizing a new
press callback; relative values remain per-frame deltas and are not replayed.

## Threading

`BindingBuilder`, `Profile`, `Processor`, `BindingCapture`, and `BindingSession`
are externally synchronized; Action does not lock these objects. Concurrent
access to an instance requires caller-provided synchronization. A
`BindingSession` and its referenced `Processor` must use the same serialized
call stream. Processor callbacks run synchronously on the calling thread and
follow the reentrancy restrictions below. A `BindingBuilder` also requires
external synchronization with its Profile through `commit()`.

The immutable definition held by a `Map` can be read concurrently, provided
the same Map object is not assigned or moved while those reads are in progress.

```cpp
#include "action/action.h"
namespace Action = GameWIP::Action;

Action::MapDefinition definition{
    .contexts = {
        {.key = "gameplay", .label = "Gameplay", .activeByDefault = true},
        {.key = "menu", .label = "Menu", .priority = 10,
         .mode = Action::Types::ContextMode::Exclusive},
    },
    .actions = {
        {.key = "player.jump", .label = "Jump", .kind = Action::Types::ActionKind::Button, .contexts = {"gameplay"}},
        {.key = "player.move", .label = "Move", .kind = Action::Types::ActionKind::Vector2, .contexts = {"gameplay"}},
    },
    .bindings = {
        {.actionKey = "player.jump",
         .source = Action::Types::Binding::Chord{{Action::Standard::Key::Space}, Action::Types::Binding::Press{}}},
    },
};

auto mapResult = Action::Map::create(std::move(definition));
auto profileResult = mapResult.value().makeDefaultProfile();
auto processorResult = Action::Processor::create(mapResult.value(), std::move(profileResult).value());

// In the game loop, after Input::System::capture(frame):
processorResult.value().update(frame, input.devices().value(), elapsed);
```

## Consumer manual

- @subpage action_quick_start - Define an action map and process captured
  Input frames.
- @subpage action_troubleshooting - Diagnose binding, scope, callback, and
  profile issues.

Standard controls can be placed directly in a binding's `controls` list. Use an
`Action::Types::Binding::ControlSelector` when a binding needs device filters,
HID or persistent identity, or value and reporting constraints. Supplied
criteria must all match; display names are not identity.

## Definitions and profiles

The map defines stable action and context keys, display labels, value kinds,
callbacks, each action's contexts, allowed trigger kinds, and the map-wide chord
rule. `MapDefinition::bindings` seeds each new profile with programmer-authored
bindings. Map definitions are immutable after creation.

A profile contains the editable bindings used by the processor. Add player
bindings with `Profile::bind()` or `Profile::addBinding()`. Save definitions
from `Profile::bindings()` and restore them with `Map::makeProfile()`.
A binding names one action and has one source. The action's context list
determines where all its bindings are active:

- `Action::Types::Binding::Chord` combines one or more Boolean controls and
  accepts any press order by default. Each selector can match a control on any
  eligible logical Input device, so one chord can span devices. When all
  selectors match controls on the same device, the chord works the same way. A
  single selector is a single-control chord. A binding has one gesture state,
  even when a selector matches controls on several devices. `ChordOrderPolicy::ListedOrder`
  requires controls to activate in the order stored in `controls`, across the
  event sequence from all matched devices.
- `Action::Types::Binding::Threshold` turns an absolute numeric component into a gesture using
  separate activation and release bounds. Bounds are compared after the binding's
  value settings; with the defaults, they use the component's reported numeric
  units. They are not restricted to `[-1, 1]`, so sensor and other raw-valued
  controls can use their full range.
- `Action::Types::Binding::Value` maps a numeric component into a Scalar or Vector2 action, or
  forwards the complete Input value to a Value action. A Value action preserves
  Boolean, scalar, Vector2, Vector3, quaternion, and spatial alternatives.
- `Action::Types::Binding::Text` forwards committed text and composition events
  to a Text action. The binding does not store a window surface.

An action can have multiple bindings, including bindings from different devices
and contexts. `Profile::bind()` offers a fluent builder; its chord span must
remain valid until `commit()` copies it into the profile. `Profile::data()`
copies definitions and enabled flags without runtime binding IDs, and
`Map::makeProfile()` restores those definitions with new runtime IDs. Profile
data is ordinary owned C++ data, so serialization format and storage remain the
game's responsibility. `Processor::applyProfile()` preserves state for
bindings whose IDs, enabled flags, and definitions are unchanged, and resets
changed bindings.

## Window input scope

Input surfaces are transient runtime IDs. `Processor::update(frame, devices,
elapsed, scope)` accepts one surface and can separately include device-wide
events with `Action::Types::UpdateScope::includeDeviceWide`. Events with another
valid surface are ignored, including their text events. Device-wide controller
events have an invalid surface and can be accepted independently.

The WindowManager defaults the Main processor to the Main surface plus
device-wide input. A Tool processor uses that Tool surface and excludes
device-wide input unless its policy is changed. Each processor still owns its
own map and profile. Scope is runtime state; `Profile::data()` never stores
Desktop `WindowId` or Input `SurfaceId` values. Scoped `BindingCapture` and
`BindingSession` overloads apply the same filter while gathering bindings.

## Triggers and callbacks

`Press` activates immediately and remains active until release. `Release`,
`Tap`, and `MultiTap`-style `Tap{count}` trigger on release; `Hold` activates
after its duration and remains active until release; `Repeat` triggers on press,
after its initial delay, and at most once per update after each elapsed interval.
Elapsed time comes from the caller. A delayed update does not emit a burst of
missed repeats.

`onTriggered` reports Press, Release, Hold, Tap, Repeat, and Text trigger events.
`onActivated`, `whileActive`, and `onDeactivated` report the action's combined
held state. `onValueChanged` reports changes to the combined action value, with
the Input control and binding that caused the latest change when available.
`onText` receives the runtime surface from the enclosing Input event together
with the original text or composition payload. Callbacks run synchronously and
must not throw. They may change context activation, but must not recursively
update, recursively change contexts, or apply a profile during an update or
context change. Button and threshold bindings do not synthesize an
activation from an initial absolute sample with an unknown previous value; they
arm after the control is released or leaves the active threshold.

## Values and combination

Button actions are active when any enabled binding is active. Scalar and Vector2
threshold and value bindings are summed per logical Input device; the value with
the greatest magnitude across devices is selected. Active chord bindings can
span devices, so their scaled values are summed once per binding and compete by
magnitude with the per-device numeric contributions. Each binding has its own
scale, inversion, deadzone, and curve settings. Action settings control
clamping, optional vector normalization, and the active threshold.

Absolute numeric inputs contribute their current value. Relative numeric inputs
contribute only the delta observed in that frame and reset on the next update.
Value actions preserve the complete Input value, including multi-component and
spatial values. Scalar and Vector2 mappings ignore non-finite samples and cap
finite overflow at the float range. Text actions forward Input text events.
Action does not infer a control's gameplay meaning.

## Contexts and chords

Overlay contexts can remain active together. The active Exclusive context with
the highest priority takes precedence; when priorities tie, the most recently
activated context wins. Overlays with priority at least that of the winning
Exclusive context remain effective. Losing a context releases its active
actions. Re-activating a context does not synthesize presses for controls that
were already held.

With `ChordResolution::MostSpecific`, a chord that is a strict selector subset
of an active longer chord in a shared effective context is shadowed, including
when the longer chord spans devices. It remains shadowed until all of its
controls are released. `Independent` disables chord shadowing. Overlapping
selectors that would let one physical control satisfy multiple chord members
are reported as ambiguous.

Chords accept any control press order by default. Set a chord's
`orderPolicy` to `ChordOrderPolicy::ListedOrder` to require its selectors to
become active in the order stored in `controls`, while every earlier control
remains held. Captured chords retain their press order, so a profile can use
that order directly when creating an ordered binding. Releasing a selector
clears its place in the sequence; it can be pressed again after earlier
selectors to complete the chord.

## Device and control resolution

Input descriptors include generic `ControlKind` metadata, separate from the
value representation and device categories. Input infers Button from Key or
Button categories, Axis from Axis, Slider, Dial, or Wheel, Switch from Switch,
and HatSwitch from Hat. Conflicting or unknown categories remain Unknown; Input
does not guess from a value type. Selectors can filter on this class without
restricting device discovery.

Bindings are resolved against connected descriptors when Input's device
revision changes. `bindingStatus()` reports disabled, inactive, unavailable,
weak, ambiguous, or shadowed bindings instead of silently choosing a weak or
ambiguous identity. A semantic Standard selector without device criteria
matches that control on every connected logical device. A Generic Standard ID
is device-local and must include a persistent device selector.

Use `bindingState()` when a live binding debug view needs to show activity.
It returns aggregate raw and gesture activity plus matched, active, and
shadowed device counts. For a chord, matched devices are those with at least
one resolved selector, and active or shadowed counts cover the devices holding
its controls while the global chord is active or shadowed.

`BindingCapture` defaults to `CaptureMode::Automatic`, which detects the input
type from received events. Set `CaptureOptions::mode` to `Chord` to ignore
numeric reports, or `Numeric` to ignore discrete controls. This lets a caller
ask the user which binding type they want before capture begins without
filtering controls by guessed device classes. `CaptureOptions::controlKind`,
`CaptureOptions::reporting`, and `CaptureOptions::componentCount` are optional
metadata filters. Component count uses descriptor metadata when present and
falls back to `ValueKind`, so it works when providers omit component labels. A
threshold trigger uses an absolute numeric component; set `reporting` to
`Absolute` to ignore relative controls during capture.
`CaptureOptions::excludedControlCategories` is also caller-controlled and
defaults to `None`. Action does not infer or impose exclusions from a control's
identity; a runtime that wants to skip sensors can opt in using Input's
`Sensor` category metadata. Controls whose providers do not supply that metadata
remain eligible.

A chord capture records each press in order and completes after every captured
control has been released. One press produces a single-control chord; overlapping
presses produce a chord without a separate single-versus-chord setting. Captured
selectors are evaluated together across eligible devices, whether capture
observed them on one device or several. Input aggregates backend reports for
each logical device. Semantic Standard IDs capture as device-independent
selectors by default, so one binding can match that control on any device. Set
`CaptureOptions::device` to filter capture and include those device criteria in
the resulting selectors. Device-local Generic IDs and HID-only controls retain the
captured device identity automatically; a Generic ID without a device selector
remains unresolved because its ordinal is local to that device.

Capture completes when all captured instances are released. An existing frame
supplied when capture starts establishes the event boundary, so events already
observed by the game are not replayed. An absolute numeric capture compares
normalized excursion from the control's neutral value. A calibrated component
reaching a reported limit completes capture immediately; otherwise capture
selects the component with the greatest observed movement during the selection
window. Relative capture compares accumulated absolute per-frame movement during
the same window. Neither mode waits for the value to settle or return to neutral.
The default selection window is 0.2 seconds. When range metadata is unavailable,
absolute candidates are compared by their observed change from the capture
baseline.
Descriptor ranges are used to compare absolute controls with different native
scales. Captures time out without a result if they remain incomplete, and an
Input discontinuity discards the partial candidate and places capture in a
resynchronizing state. Capture resumes from later complete frames; its timeout
continues to elapse during recovery. Captured selectors preserve weak identity
status when device or control descriptors cannot safely identify a control
across reconnects. A first observed active Boolean report can begin capture
even when Input has not yet established a prior released-state baseline.

Capture and binding can be separate operations. `BindingCapture` returns a
`CapturedChord` or `CapturedValue` without changing a profile. Keep the capture
object alive while the application displays the result or asks how to use it.
The fluent profile builder can then create the accepted binding:

```cpp
const Action::Types::Binding::Captured *captured = capture.result();
if(captured == nullptr)
{
    return;
}

if(const auto *chord = std::get_if<Action::Types::Binding::CapturedChord>(&captured->source))
{
    auto binding = profile.bind("player.jump")
                       .chord(chord->controls, Action::Types::Binding::Press{})
                       .commit();
}
else if(const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured->source))
{
    auto binding = profile.bind("player.look")
                       .value(value->control, value->component, Action::Types::ActionComponent::X)
                       .commit();
}
```

The caller can instead keep the captured control for display, offer threshold
or value settings, or discard it without touching the profile. A numeric
component's reporting mode is included in `CapturedValue`, so the caller does
not need to ask the user to select absolute versus relative input again.
`BindingSession` is the convenience workflow when capture should also activate
the map's exclusive binding-capture context. Use `createCaptureOnly()` to
review the control before binding, or `createAndBind()` to apply a binding
recipe automatically. Destruction and move assignment release the context on a
best-effort basis; call `cancel()` explicitly when the caller must inspect a
release failure.

`BindingCapture::isChordComplete(expected)` checks whether the controls observed
so far match every expected selector. Each expected selector must match a
different captured control. It can provide early UI feedback while capture
waits for all controls to be released; it returns false after cancellation,
interruption, or timeout.

`controlsToString()` formats standard controls with common English labels,
includes available HID identity fields and selector filters, and uses generic
identities for controls without a common name. It is a display aid, not a
replacement for the selectors or a localization system.

`Profile::findBindingsForAction(actionKey)` returns the binding IDs associated
with an action. A valid profile with no matching bindings returns a successful
empty list; an invalid profile returns `NotOpen`. The IDs are profile-local and
should not be saved as persistent identifiers.

## Related pages

- @ref action_quick_start
- @ref action_troubleshooting
- @ref input_library
- @ref project_library_compatibility
- @ref project_structure
