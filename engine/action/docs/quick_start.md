@page action_quick_start Quick start

Define the actions and bindings once in a map, then create an editable profile
and processor. The caller supplies each captured Input frame:

```cpp
#include "action/action.h"

namespace Action = GameWIP::Action;

Action::MapDefinition definition{
    .contexts = {{.key = "gameplay", .activeByDefault = true}},
    .actions = {{.key = "player.jump", .kind = Action::Types::ActionKind::Button, .contexts = {"gameplay"}}},
    .bindings = {{.actionKey = "player.jump",
                  .source = Action::Types::Binding::Chord{{Action::Standard::Key::Space}, Action::Types::Binding::Press{}}}},
};

auto map = Action::Map::create(std::move(definition));
if(!map.ok())
{
    return 1;
}
auto profile = map.value().makeDefaultProfile();
if(!profile.ok())
{
    return 1;
}
auto processor = Action::Processor::create(map.value(), std::move(profile).value());
if(!processor.ok())
{
    return 1;
}

// After Input::System::capture(frame), pass that frame and its descriptors.
const auto jump = map.value().findAction("player.jump");
const auto update = processor.value().update(frame, devices, elapsed);
if(update.ok() && jump.has_value())
{
    const Action::Types::ActionState *state = processor.value().state(*jump);
    const bool pressedThisFrame = state != nullptr && state->activated;
}
```

`Action::Map` owns the stable action definitions. `Action::Profile` owns the
editable binding choices. `Action::Processor` resolves those bindings against
the descriptors and evaluates one frame. Action does not capture Input or
choose a window.

## Window surface scope

Pass an Input surface to one processor when its keyboard, pointer, and text
bindings should come from a particular window. Device-wide input can be
included independently:

```cpp
Action::Types::UpdateScope scope{
    .surface = mainSurface,
    .includeDeviceWide = true,
};
const auto update = processor.update(frame, devices, elapsed, scope);
```

WindowManager sets this scope for its managed processors. Main uses its own
surface and includes controllers by default; a Tool uses its own surface and
excludes device-wide events by default. See @ref window_manager_quick_start
for the top-level flow.

## Profile data

`Profile::data()` returns owned binding definitions without runtime IDs or
window surface IDs. Store that value in the application's configuration layer,
then restore it with `Map::makeProfile(data)`. The application owns the file
format and schema version.

See @ref action_library for binding types, contexts, capture, and callback
details.
