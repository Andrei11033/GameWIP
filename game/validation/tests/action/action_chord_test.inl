/// @file action_chord_test.inl
/// @brief Verifies chord priority and release behavior.
void testChordResolution(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    CallbackCounts singleCallbacks{};
    CallbackCounts chordCallbacks{};
    CallbackCounts fullChordCallbacks{};
    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const Action::Types::Binding::ControlSelector keyB =
        fixture.selector("key-b", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const Action::Types::Binding::ControlSelector keyC =
        fixture.selector("key-c", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const std::array<Action::Types::Binding::ControlSelector, 2> chordControls{keyA, keyB};
    const std::array<Action::Types::Binding::ControlSelector, 3> fullChordControls{keyA, keyB, keyC};

    Action::MapDefinition definition = baseDefinition({
        {.key = "single", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(singleCallbacks)},
        {.key = "chord", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(chordCallbacks)},
        {.key = "full-chord", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(fullChordCallbacks)},
    });
    definition.bindings.push_back(chordBinding("single", "gameplay", std::span{&keyA, 1}));
    definition.bindings.push_back(chordBinding("chord", "gameplay", chordControls));
    definition.bindings.push_back(chordBinding("full-chord", "gameplay", fullChordControls));
    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("chord map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto singleAction = map.findAction("single");
    const auto chordAction = map.findAction("chord");
    const auto fullChordAction = map.findAction("full-chord");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue(
           "chord map resolves",
           singleAction.has_value() && chordAction.has_value() && fullChordAction.has_value() && profileResult.ok()))
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("chord processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, false));
    static_cast<void>(context.expectTrue("chord baseline is processed", fixture.update(processor)));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("subset press is processed", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *singleAction, true, "subset binding activates first"));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(context.expectTrue("specific chord press is processed", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *chordAction, true, "specific chord activates"));
    static_cast<void>(context.expectEq("subset binding reports Shadowed", Action::Types::Binding::Status::Shadowed, processor.bindingStatus({1})));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, true));
    static_cast<void>(context.expectTrue("most-specific chord activates", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *fullChordAction, true, "most-specific chord owns the action"));
    static_cast<void>(expectActionActive(context, processor, *chordAction, false, "shorter chord is shadowed"));
    static_cast<void>(context.expectEq(
        "short chord stays shadowed by a nested longer chord",
        Action::Types::Binding::Status::Shadowed,
        processor.bindingStatus({1})));
    static_cast<void>(context.expectEq(
        "middle chord is shadowed by a nested longer chord",
        Action::Types::Binding::Status::Shadowed,
        processor.bindingStatus({2})));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, false));
    static_cast<void>(context.expectTrue("most-specific chord releases", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *fullChordAction, false, "most-specific chord deactivates"));
    static_cast<void>(expectActionActive(context, processor, *chordAction, false, "middle chord remains latched"));
    static_cast<void>(context.expectEq(
        "short chord remains shadowed through nested release",
        Action::Types::Binding::Status::Shadowed,
        processor.bindingStatus({1})));
    static_cast<void>(context.expectEq(
        "middle chord remains shadowed until all its controls release",
        Action::Types::Binding::Status::Shadowed,
        processor.bindingStatus({2})));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(context.expectTrue("partial chord release is processed", fixture.update(processor)));
    static_cast<void>(
        context.expectEq("subset stays shadowed while its key remains held", Action::Types::Binding::Status::Shadowed, processor.bindingStatus({1})));
    static_cast<void>(expectActionActive(context, processor, *chordAction, false, "specific chord releases"));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("all chord controls release", fixture.update(processor)));
    static_cast<void>(
        context.expectEq("subset becomes available after full release", Action::Types::Binding::Status::Ready, processor.bindingStatus({1})));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("subset reactivates on a new press", fixture.update(processor)));
    static_cast<void>(expectActionActive(context, processor, *singleAction, true, "subset action can activate again"));
    static_cast<void>(context.expectEq("subset receives two distinct presses", 2, singleCallbacks.triggered));
    static_cast<void>(context.expectEq("specific chord receives one activation", 1, chordCallbacks.triggered));

    const Action::Types::Binding::ControlSelector anyButton = Action::Types::Binding::ControlSelector::matching(
        {},
        {
            .controlKind = Input::Types::ControlKind::Button,
            .valueKind = Input::Types::ValueKind::Boolean,
        });
    const Action::Types::Binding::ControlSelector exactKeyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const std::array<Action::Types::Binding::ControlSelector, 2> overlappingControls{anyButton, exactKeyA};
    Action::MapDefinition overlappingDefinition = baseDefinition({{.key = "overlapping.chord", .kind = Action::Types::ActionKind::Button}});
    overlappingDefinition.bindings.push_back(chordBinding("overlapping.chord", "gameplay", overlappingControls));
    auto overlappingMapResult = Action::Map::create(std::move(overlappingDefinition));
    if(!context.expectTrue("overlapping selector map is valid", overlappingMapResult.ok()))
    {
        return;
    }
    Action::Map overlappingMap = std::move(overlappingMapResult).value();
    auto overlappingProfile = overlappingMap.makeDefaultProfile();
    if(!context.expectTrue("overlapping selector profile is created", overlappingProfile.ok()))
    {
        return;
    }
    auto overlappingProcessor = Action::Processor::create(overlappingMap, std::move(overlappingProfile).value());
    if(!context.expectTrue("overlapping selector processor is created", overlappingProcessor.ok()))
    {
        return;
    }
    Action::Processor ambiguousProcessor = std::move(overlappingProcessor).value();
    static_cast<void>(context.expectTrue("overlapping selector descriptors resolve", fixture.update(ambiguousProcessor)));
    static_cast<void>(context.expectEq(
        "one physical control cannot satisfy two chord members",
        Action::Types::Binding::Status::Ambiguous,
        ambiguousProcessor.bindingStatus({1})));
}
