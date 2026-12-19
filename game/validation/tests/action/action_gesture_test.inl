/// @file action_gesture_test.inl
/// @brief Verifies gesture triggers, held state, and contexts.
void testGesturesAndContexts(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    CallbackCounts gameplayCallbacks{};
    CallbackCounts menuCallbacks{};
    CallbackCounts releaseCallbacks{};
    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);

    Action::MapDefinition definition = baseDefinition({
        {.key = "player.fire", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(gameplayCallbacks)},
        {.key = "menu.select", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(menuCallbacks), .contexts = {"menu"}},
        {.key = "player.release",
         .kind = Action::Types::ActionKind::Button,
         .callbacks = callbacks(releaseCallbacks),
         .allowedTriggers = {Action::Types::Binding::TriggerKind::Release}},
    });
    definition.bindings.push_back(chordBinding("player.fire", std::span{&keyA, 1}));
    definition.bindings.push_back(chordBinding("menu.select", std::span{&keyA, 1}));
    definition.bindings.push_back(chordBinding("player.release", std::span{&keyA, 1}, Action::Types::Binding::Release{}));

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("gesture map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto fireAction = map.findAction("player.fire");
    const auto menuAction = map.findAction("menu.select");
    const auto menuContext = map.findContext("menu");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue(
           "gesture map resolves and has a profile",
           fireAction.has_value() && menuAction.has_value() && menuContext.has_value() && profileResult.ok()) ||
       !fireAction.has_value() || !menuAction.has_value() || !menuContext.has_value())
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("initial key state is processed", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *fireAction, false, "button state starts inactive"));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("key press is processed", fixture.update(processor)));
    const Action::Types::ActionState *fireState = processor.state(*fireAction);
    static_cast<void>(context.expectTrue("Press activates the action", fireState != nullptr && fireState->active && fireState->activated));
    static_cast<void>(context.expectEq("Press emits one trigger", 1, gameplayCallbacks.triggered));
    static_cast<void>(context.expectEq("Press emits one activation callback", 1, gameplayCallbacks.activated));
    static_cast<void>(context.expectEq("active action runs its frame callback", 1, gameplayCallbacks.activeFrames));

    static_cast<void>(context.expectTrue("held state is processed without another edge", fixture.update(processor)));
    fireState = processor.state(*fireAction);
    static_cast<void>(context.expectTrue("held state remains active", fireState != nullptr && fireState->active && !fireState->activated));
    static_cast<void>(context.expectEq("active callback runs once per update", 2, gameplayCallbacks.activeFrames));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("Gameplay release is processed", fixture.update(processor)));
    static_cast<void>(context.expectEq("Release gesture fires while its context is active", 1, releaseCallbacks.triggered));
    static_cast<void>(
        context.expectEq("Release gesture identifies its event", Action::Types::Binding::TriggerKind::Release, releaseCallbacks.lastTrigger));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("Gameplay binding can activate again", fixture.update(processor)));

    static_cast<void>(context.expectTrue("exclusive context activates", processor.setContextActive(*menuContext, true).ok()));
    fireState = processor.state(*fireAction);
    const Action::Types::ActionState *menuState = processor.state(*menuAction);
    static_cast<void>(context.expectTrue(
        "context switch releases old action without synthesizing the new one",
        fireState != nullptr && !fireState->active && menuState != nullptr && !menuState->active));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("release under the menu context is processed", fixture.update(processor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("new press activates the menu binding", fixture.update(processor)));
    menuState = processor.state(*menuAction);
    static_cast<void>(context.expectTrue("menu action activates after a fresh press", menuState != nullptr && menuState->active));
    static_cast<void>(context.expectEq("menu receives only its own press", 1, menuCallbacks.triggered));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("final release is processed", fixture.update(processor)));
}

/// @brief Preserves matched held controls when unrelated descriptors change.
void testDescriptorRefreshKeepsHeldControls(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    CallbackCounts counts{};
    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    Action::MapDefinition definition = baseDefinition({
        {.key = "player.fire", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(counts)},
    });
    definition.bindings.push_back(chordBinding("player.fire", std::span{&keyA, 1}));

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("descriptor refresh map is valid", mapResult.ok()))
    {
        return;
    }

    Action::Map map = std::move(mapResult).value();
    const auto action = map.findAction("player.fire");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue("action and profile resolve", action.has_value() && profileResult.ok()) || !action.has_value())
    {
        return;
    }

    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("processor is created", processorResult.ok()))
    {
        return;
    }

    Action::Processor processor = std::move(processorResult).value();
    const Action::Types::Binding::Id binding = processor.profile().bindings().front().id;
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("initial key state is processed", fixture.update(processor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("key press activates the action", fixture.update(processor)));
    static_cast<void>(context.expectEq("held binding resolves", Action::Types::Binding::Status::Ready, processor.bindingStatus(binding)));

    Input::Types::ElementId unrelatedAxis{};
    static_cast<void>(context.expectTrue("unrelated device is added", fixture.addSecondaryAxis("unrelated-device", "unrelated-axis", unrelatedAxis)));
    static_cast<void>(context.expectTrue("descriptor update is processed", fixture.update(processor)));

    const Action::Types::ActionState *state = processor.state(*action);
    static_cast<void>(context.expectEq(
        "binding remains resolved after descriptor change",
        Action::Types::Binding::Status::Ready,
        processor.bindingStatus(binding)));
    static_cast<void>(context.expectTrue("unrelated descriptor change preserves the held action", state != nullptr && state->active));
    static_cast<void>(context.expectEq("unrelated descriptor change does not deactivate the action", 0, counts.deactivated));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("key release is processed", fixture.update(processor)));
    state = processor.state(*action);
    static_cast<void>(context.expectTrue("preserved action deactivates on its real release", state != nullptr && !state->active));
    static_cast<void>(context.expectEq("real release emits one deactivation", 1, counts.deactivated));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("key can activate before disconnect", fixture.update(processor)));
    static_cast<void>(context.expectTrue("active device disconnects", fixture.source.removeDevice(fixture.primaryDevice).ok()));
    static_cast<void>(context.expectTrue("device disconnect is processed", fixture.update(processor)));
    state = processor.state(*action);
    static_cast<void>(context.expectTrue("disconnected control does not leave a stale active action", state != nullptr && !state->active));
    static_cast<void>(context.expectFalse(
        "disconnected device no longer resolves the binding",
        processor.bindingStatus(binding) == Action::Types::Binding::Status::Ready));
}

/// @brief Avoids synthesizing edges from unknown initial absolute values.
void testUnknownInputBaseline(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    CallbackCounts keyCallbacks{};
    CallbackCounts axisCallbacks{};
    const Action::Types::Binding::ControlSelector key =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const Action::Types::Binding::ControlSelector axis = fixture.selector("axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    Action::MapDefinition definition = baseDefinition({
        {.key = "key.press", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(keyCallbacks)},
        {.key = "axis.high", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(axisCallbacks)},
    });
    definition.bindings.push_back(chordBinding("key.press", std::span{&key, 1}));
    definition.bindings.push_back({
        .actionKey = "axis.high",
        .source =
            Action::Types::Binding::Threshold{
                .control = axis,
                .threshold =
                    {
                        .condition = Action::Types::Binding::AxisCondition::Above,
                        .activationHigh = 0.7F,
                        .releaseHigh = 0.5F,
                    },
            },
    });

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("baseline map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto keyAction = map.findAction("key.press");
    const auto axisAction = map.findAction("axis.high");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue("baseline actions and profile resolve", keyAction.has_value() && axisAction.has_value() && profileResult.ok()) ||
       !keyAction.has_value() || !axisAction.has_value())
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("baseline processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.9F));
    static_cast<void>(context.expectTrue("first unknown samples are processed", fixture.update(processor)));
    static_cast<void>(context.expectEq("unknown button baseline does not synthesize a press", 0, keyCallbacks.triggered));
    static_cast<void>(context.expectEq("unknown axis baseline does not synthesize a threshold", 0, axisCallbacks.triggered));
    static_cast<void>(expectActionActive(context, processor, *keyAction, false, "unknown button baseline stays inactive"));
    static_cast<void>(expectActionActive(context, processor, *axisAction, false, "unknown axis baseline stays inactive"));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.2F));
    static_cast<void>(context.expectTrue("release and threshold exit arm the controls", fixture.update(processor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.9F));
    static_cast<void>(context.expectTrue("known transitions activate both bindings", fixture.update(processor)));
    static_cast<void>(context.expectEq("known button edge triggers once", 1, keyCallbacks.triggered));
    static_cast<void>(context.expectEq("known axis crossing triggers once", 1, axisCallbacks.triggered));
}

/// @brief Rejects profile replacement from callbacks during context transitions.
void testProfileApplyDuringContextChange(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    ProfileApplyAttempt attempt{};
    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    Action::ActionDefinition action{
        .key = "player.fire",
        .kind = Action::Types::ActionKind::Button,
        .callbacks = {.userData = &attempt, .onDeactivated = applyProfileOnDeactivated},
    };
    Action::MapDefinition definition = baseDefinition({std::move(action)});
    definition.bindings.push_back(chordBinding("player.fire", std::span{&keyA, 1}));
    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("map with context callback is created", mapResult.ok()))
    {
        return;
    }

    Action::Map map = std::move(mapResult).value();
    const auto menu = map.findContext("menu");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue("context and profile resolve", menu.has_value() && profileResult.ok()) || !menu.has_value())
    {
        return;
    }

    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("processor is created", processorResult.ok()))
    {
        return;
    }

    Action::Processor processor = std::move(processorResult).value();
    Action::Profile profile = processor.profile();
    attempt.processor = &processor;
    attempt.profile = &profile;
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("initial state is processed", fixture.update(processor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("binding becomes active", fixture.update(processor)));

    const auto changed = processor.setContextActive(*menu, true);
    static_cast<void>(context.expectTrue("context change succeeds", changed.ok()));
    static_cast<void>(context.expectEq("deactivation callback runs once", 1, attempt.attempts));
    static_cast<void>(context.expectEq("profile mutation is rejected during context change", Code::ResourceBusy, attempt.result));
}

/// @brief Verifies hold, multi-tap, and repeat timing from caller-supplied frame durations.
void testGestureTiming(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    CallbackCounts holdCallbacks{};
    CallbackCounts tapCallbacks{};
    CallbackCounts repeatCallbacks{};
    CallbackCounts zeroDelayRepeatCallbacks{};
    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);

    Action::MapDefinition definition = baseDefinition({
        {.key = "hold",
         .kind = Action::Types::ActionKind::Button,
         .callbacks = callbacks(holdCallbacks),
         .allowedTriggers = {Action::Types::Binding::TriggerKind::Hold}},
        {.key = "double-tap",
         .kind = Action::Types::ActionKind::Button,
         .callbacks = callbacks(tapCallbacks),
         .allowedTriggers = {Action::Types::Binding::TriggerKind::Tap}},
        {.key = "repeat",
         .kind = Action::Types::ActionKind::Button,
         .callbacks = callbacks(repeatCallbacks),
         .allowedTriggers = {Action::Types::Binding::TriggerKind::Repeat}},
        {.key = "zero-delay-repeat",
         .kind = Action::Types::ActionKind::Button,
         .callbacks = callbacks(zeroDelayRepeatCallbacks),
         .allowedTriggers = {Action::Types::Binding::TriggerKind::Repeat}},
    });
    definition.bindings.push_back(chordBinding("hold", std::span{&keyA, 1}, Action::Types::Binding::Hold{Action::Types::Seconds{0.09F}}));
    definition.bindings.push_back(
        chordBinding("double-tap", std::span{&keyA, 1}, Action::Types::Binding::Tap{.count = 2, .maximumDuration = Action::Types::Seconds{0.2F}}));
    definition.bindings.push_back(chordBinding(
        "repeat",
        std::span{&keyA, 1},
        Action::Types::Binding::Repeat{.initialDelay = Action::Types::Seconds{0.04F}, .interval = Action::Types::Seconds{0.02F}}));
    definition.bindings.push_back(chordBinding(
        "zero-delay-repeat",
        std::span{&keyA, 1},
        Action::Types::Binding::Repeat{.initialDelay = Action::Types::Seconds{0.0F}, .interval = Action::Types::Seconds{0.09F}}));

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("timed gesture map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto holdAction = map.findAction("hold");
    const auto tapAction = map.findAction("double-tap");
    const auto repeatAction = map.findAction("repeat");
    const auto zeroDelayRepeatAction = map.findAction("zero-delay-repeat");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue(
           "timed gesture actions resolve",
           holdAction.has_value() && tapAction.has_value() && repeatAction.has_value() && zeroDelayRepeatAction.has_value() && profileResult.ok()) ||
       !holdAction.has_value() || !tapAction.has_value() || !repeatAction.has_value() || !zeroDelayRepeatAction.has_value())
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("timed gesture processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("timed gesture baseline is processed", fixture.update(processor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("first press starts timing", fixture.update(processor, 0.02F)));
    static_cast<void>(context.expectEq("Repeat triggers immediately on press", 1, repeatCallbacks.triggered));
    static_cast<void>(context.expectEq("zero-delay Repeat triggers once immediately", 1, zeroDelayRepeatCallbacks.triggered));
    static_cast<void>(context.expectEq("Hold waits for its duration", 0, holdCallbacks.triggered));
    static_cast<void>(context.expectEq("Tap waits for release", 0, tapCallbacks.triggered));

    static_cast<void>(context.expectTrue("repeat delay advances", fixture.update(processor, 0.06F)));
    static_cast<void>(context.expectEq("zero-delay Repeat does not duplicate its press trigger", 1, zeroDelayRepeatCallbacks.triggered));
    static_cast<void>(context.expectTrue("hold duration advances", fixture.update(processor, 0.04F)));
    static_cast<void>(context.expectEq("Hold triggers once after its duration", 1, holdCallbacks.triggered));
    static_cast<void>(context.expectEq("Hold activates its action", 1, holdCallbacks.activated));
    static_cast<void>(context.expectTrue("repeated updates emit repeat callbacks", repeatCallbacks.triggered >= 3));
    static_cast<void>(context.expectEq("zero-delay Repeat waits one interval", 2, zeroDelayRepeatCallbacks.triggered));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("first tap release is processed", fixture.update(processor, 0.01F)));
    static_cast<void>(context.expectTrue("first tap does not complete a two-tap gesture", tapCallbacks.triggered == 0));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("second tap press is processed", fixture.update(processor, 0.01F)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("second tap release completes the gesture", fixture.update(processor, 0.01F)));
    static_cast<void>(context.expectEq("two taps emit one Tap trigger", 1, tapCallbacks.triggered));
    static_cast<void>(context.expectEq("Tap trigger is identified", Action::Types::Binding::TriggerKind::Tap, tapCallbacks.lastTrigger));

    const Action::Types::ActionState *holdState = processor.state(*holdAction);
    const Action::Types::ActionState *repeatState = processor.state(*repeatAction);
    const Action::Types::ActionState *zeroDelayRepeatState = processor.state(*zeroDelayRepeatAction);
    static_cast<void>(context.expectTrue(
        "held gestures deactivate on release",
        holdState != nullptr && !holdState->active && repeatState != nullptr && !repeatState->active && zeroDelayRepeatState != nullptr &&
            !zeroDelayRepeatState->active));
}

/// @brief Verifies threshold entry and release use separate hysteresis bounds.
void testThresholdHysteresis(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    CallbackCounts callbacksForAxis{};
    const Action::Types::Binding::ControlSelector axis = fixture.selector("axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    Action::MapDefinition definition = baseDefinition({
        {.key = "throttle.active", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(callbacksForAxis)},
    });
    definition.bindings.push_back({
        .actionKey = "throttle.active",
        .source =
            Action::Types::Binding::Threshold{
                .control = axis,
                .threshold =
                    {
                        .condition = Action::Types::Binding::AxisCondition::Above,
                        .activationHigh = 42.0F,
                        .releaseHigh = 38.0F,
                    },
            },
    });

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("threshold map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto action = map.findAction("throttle.active");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue("threshold action and profile resolve", action.has_value() && profileResult.ok()) || !action.has_value())
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("threshold processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(context.expectTrue("threshold baseline is processed", fixture.update(processor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 40.0F));
    static_cast<void>(context.expectTrue("value below an unnormalized activation bound remains inactive", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *action, false, "threshold does not activate early"));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 44.0F));
    static_cast<void>(context.expectTrue("value above activation bound is processed", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *action, true, "threshold activates"));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 40.0F));
    static_cast<void>(context.expectTrue("value between bounds is processed", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *action, true, "threshold remains active above release bound"));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 36.0F));
    static_cast<void>(context.expectTrue("value below release bound is processed", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *action, false, "threshold releases below its release bound"));
    static_cast<void>(context.expectEq("hysteresis emits one press", 1, callbacksForAxis.triggered));
}
