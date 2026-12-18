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
4. After the game captures an Input frame, pass the frame and current
   `Input::System::devices()` descriptors to `Processor::update()`.
5. Save or load the profile in the game's configuration layer by reading and
   writing `Profile::bindings()`.

The processor reads `Frame::events()` and the full descriptors supplied to
`update()`. It does not require Input's optional source-detail or held-state
capture. Call `wantsTextInput()` to learn whether an active Text binding needs
text events; the caller enables or disables text capture through Input.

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
        {.key = "player.jump", .label = "Jump", .kind = Action::Types::ActionKind::Button},
        {.key = "player.move", .label = "Move", .kind = Action::Types::ActionKind::Vector2},
    },
    .bindings = {
        {.actionKey = "player.jump", .contextKey = "gameplay",
         .source = Action::Types::Binding::Chord{{Action::Standard::Key::Space}, Action::Types::Binding::Press{}}},
    },
};

auto mapResult = Action::Map::create(std::move(definition));
auto profileResult = mapResult.value().makeDefaultProfile();
auto processorResult = Action::Processor::create(mapResult.value(), std::move(profileResult).value());

// In the game loop, after Input::System::capture(frame):
processorResult.value().update(frame, input.devices().value(), elapsed);
```

Standard controls can be placed directly in a binding's `controls` list. Use an
`Action::Types::Binding::ControlSelector` when a binding needs device filters,
HID or persistent identity, or value and reporting constraints. Supplied
criteria must all match; display names are not identity.

## Definitions and profiles

The map defines stable action and context keys, display labels, value kinds,
callbacks, allowed contexts, allowed binding trigger kinds, and the map-wide
chord rule. `MapDefinition::bindings` seeds each new profile with the
programmer-authored bindings. Map definitions are immutable after creation.

A profile contains the editable bindings used by the processor. Add player
bindings with `Profile::bind()` or `Profile::addBinding()`. Save definitions
from `Profile::bindings()` and restore them with `Map::makeProfile()`.
A binding names one action and one context and has one source:

- `Action::Types::Binding::Chord` combines one or more Boolean controls in any press order.
- `Action::Types::Binding::Threshold` turns an absolute numeric component into a gesture using
  separate activation and release bounds.
- `Action::Types::Binding::Value` maps a numeric component into a Scalar or Vector2 action, or
  forwards the complete Input value to a Value action.
- `Action::Types::Binding::Text` forwards committed text and composition events to a Text action.

An action can have multiple bindings, including bindings from different devices
and contexts. `Profile::bind()` offers a fluent builder; its chord span must
remain valid until `commit()` copies it into the profile. Profile data is
ordinary owned C++ data, so serialization format and storage remain the game's
responsibility. `Processor::applyProfile()` preserves state for bindings whose
IDs, enabled flags, and definitions are unchanged, and resets changed bindings.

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
`onText` receives the original Input text or composition event. Callbacks run
synchronously and must not throw. They may change context activation, but must
not recursively update, recursively change contexts, or apply a profile during
an update or context change. Button and threshold bindings do not synthesize an
activation from an initial absolute sample with an unknown previous value; they
arm after the control is released or leaves the active threshold.

## Values and combination

Button actions are active when any enabled binding is active. Scalar and Vector2
bindings are summed per logical Input device; the value with the greatest
magnitude across devices is selected. This lets several keys contribute one
device's movement while a gamepad contributes independently. Each binding has
its own scale, inversion, deadzone, and curve settings. Action settings control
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
of an active longer chord in the same context is shadowed. It remains shadowed
until all of its controls are released. `Independent` disables chord
shadowing. Overlapping selectors that would let one physical control satisfy
multiple chord members are reported as ambiguous.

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

`BindingCapture` defaults to `CaptureMode::Automatic`, which detects the input
type from received events. Set `CaptureOptions::mode` to `Chord` to ignore
numeric reports, or `Numeric` to ignore discrete controls. This lets a caller
ask the user which binding type they want before capture begins without
filtering controls by guessed device classes. `CaptureOptions::controlKind`
and `CaptureOptions::reporting` remain optional, explicit metadata filters.
A threshold trigger uses an absolute numeric component; set `reporting` to
`Absolute` to ignore relative controls during capture.

A chord capture records each press in order and completes after every captured
control has been released. One press produces a single-control chord; overlapping
presses produce a chord without a separate single-versus-chord setting. Input
aggregates backend reports for each logical
device. Semantic Standard IDs capture as device-independent selectors by
default, so one binding can match that control on any device. Set
`CaptureOptions::device` to filter capture and retain a device scope in the
result. Device-local Generic IDs and HID-only controls retain the captured
device identity automatically; a Generic ID without a device selector remains
unresolved because its ordinal is local to that device.

Capture completes when all captured instances are released. An existing frame
supplied when capture starts establishes the event boundary, so events already
observed by the game are not replayed. An absolute numeric capture selects the
component with the greatest normalized excursion and completes after movement
stays within the settle threshold for the settle interval; it does not need to
return to neutral. Changes below the threshold do not reset settling for controls
with known numeric ranges; the default threshold is 1% of the descriptor scale.
Uncalibrated controls require an unchanged value. The default settle interval is
0.2 seconds. Relative capture selects the component with the greatest accumulated
absolute movement and completes after a quiet interval.
Descriptor ranges are used to compare absolute controls with different native
scales. Captures time out without a result if they remain incomplete, and an
Input discontinuity discards the partial candidate and places capture in a
resynchronizing state. Capture resumes from later complete frames; its timeout
continues to elapse during recovery. Captured selectors preserve weak identity
status when device or control descriptors cannot safely identify a control
across reconnects. A first observed active Boolean report can begin capture
even when Input has not yet established a prior released-state baseline.

Capture and binding are separate operations. `BindingCapture` returns a
`CapturedChord` or `CapturedValue`; it never changes a profile. Keep the capture
object alive while the application displays the result or asks how to use it.
Only commit a profile edit after the user or game accepts the choice:

```cpp
const Action::Types::Binding::Captured *captured = capture.result();
if(captured == nullptr)
{
    return;
}

if(const auto *chord = std::get_if<Action::Types::Binding::CapturedChord>(&captured->source))
{
    auto binding = profile.bind("player.jump", "gameplay")
                       .chord(chord->controls, Action::Types::Binding::Press{})
                       .commit();
}
else if(const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured->source))
{
    auto binding = profile.bind("player.look", "gameplay")
                       .value(value->control, value->component, Action::Types::ActionComponent::X)
                       .commit();
}
```

The caller can instead keep the captured control for display, offer threshold
or value settings, or discard it without touching the profile. A numeric
component's reporting mode is included in `CapturedValue`, so the caller does
not need to ask the user to select absolute versus relative input again.

## Related pages

- @ref input_library
- @ref project_library_compatibility
- @ref project_structure
