/// @file action_chord_test.inl
/// @brief Verifies chord priority, release, and cross-device behavior.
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
    definition.bindings.push_back(chordBinding("single", std::span{&keyA, 1}));
    definition.bindings.push_back(chordBinding("chord", chordControls));
    definition.bindings.push_back(chordBinding("full-chord", fullChordControls));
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
           singleAction.has_value() && chordAction.has_value() && fullChordAction.has_value() && profileResult.ok()) ||
       !singleAction.has_value() || !chordAction.has_value() || !fullChordAction.has_value())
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
    overlappingDefinition.bindings.push_back(chordBinding("overlapping.chord", overlappingControls));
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

    CallbackCounts anyOrderCallbacks{};
    CallbackCounts listedOrderCallbacks{};
    Action::MapDefinition orderDefinition = baseDefinition(
        {{.key = "any-order", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(anyOrderCallbacks)},
         {.key = "listed-order", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(listedOrderCallbacks)}});
    Action::Types::Binding::Definition listedBinding = chordBinding("listed-order", chordControls);
    std::get<Action::Types::Binding::Chord>(listedBinding.source).orderPolicy = Action::Types::Binding::ChordOrderPolicy::ListedOrder;
    orderDefinition.bindings.push_back(chordBinding("any-order", chordControls));
    orderDefinition.bindings.push_back(std::move(listedBinding));
    auto orderMapResult = Action::Map::create(std::move(orderDefinition));
    if(!context.expectTrue("chord order map is valid", orderMapResult.ok()))
    {
        return;
    }
    Action::Map orderMap = std::move(orderMapResult).value();
    const auto anyOrderAction = orderMap.findAction("any-order");
    const auto listedOrderAction = orderMap.findAction("listed-order");
    auto orderProfile = orderMap.makeDefaultProfile();
    if(!context.expectTrue("chord order map resolves", anyOrderAction.has_value() && listedOrderAction.has_value() && orderProfile.ok()) ||
       !anyOrderAction.has_value() || !listedOrderAction.has_value())
    {
        return;
    }
    auto orderProcessorResult = Action::Processor::create(orderMap, std::move(orderProfile).value());
    if(!context.expectTrue("chord order processor is created", orderProcessorResult.ok()))
    {
        return;
    }
    Action::Processor orderProcessor = std::move(orderProcessorResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(context.expectTrue("chord order baseline is processed", fixture.update(orderProcessor)));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(context.expectTrue("first out-of-order chord member is processed", fixture.update(orderProcessor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("second out-of-order chord member is processed", fixture.update(orderProcessor)));
    static_cast<void>(expectActionActive(context, orderProcessor, *anyOrderAction, true, "any-order chord accepts either press order"));
    static_cast<void>(expectActionActive(context, orderProcessor, *listedOrderAction, false, "listed-order chord rejects the wrong order"));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(context.expectTrue("out-of-order member release is processed", fixture.update(orderProcessor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(context.expectTrue("re-pressed member follows the listed order", fixture.update(orderProcessor)));
    static_cast<void>(
        expectActionActive(context, orderProcessor, *listedOrderAction, true, "listed-order chord activates after controls enter in order"));
    static_cast<void>(context.expectEq("listed-order chord triggers once", 1, listedOrderCallbacks.triggered));

    auto builderProfileResult = orderMap.makeDefaultProfile();
    if(context.expectTrue("ordered chord builder profile is created", builderProfileResult.ok()))
    {
        Action::Profile builderProfile = std::move(builderProfileResult).value();
        const auto defaultOrderBinding = builderProfile.bind("any-order").chord(chordControls).commit();
        static_cast<void>(context.expectTrue(
            "fluent chord builder defaults to any press order",
            defaultOrderBinding.ok() && std::get<Action::Types::Binding::Chord>(builderProfile.bindings().back().definition.source).orderPolicy ==
                                            Action::Types::Binding::ChordOrderPolicy::AnyOrder));

        const auto builderBinding = builderProfile.bind("listed-order")
                                        .chord(chordControls, Action::Types::Binding::Press{}, Action::Types::Binding::ChordOrderPolicy::ListedOrder)
                                        .commit();
        static_cast<void>(context.expectTrue("fluent builder accepts listed chord order", builderBinding.ok()));
        static_cast<void>(context.expectTrue(
            "fluent builder retains listed chord order",
            builderBinding.ok() && std::get<Action::Types::Binding::Chord>(builderProfile.bindings().back().definition.source).orderPolicy ==
                                       Action::Types::Binding::ChordOrderPolicy::ListedOrder));
    }

    Action::MapDefinition invalidOrderDefinition = baseDefinition({{.key = "invalid-order", .kind = Action::Types::ActionKind::Button}});
    Action::Types::Binding::Definition invalidOrderBinding = chordBinding("invalid-order", std::span{&keyA, 1});
    std::get<Action::Types::Binding::Chord>(invalidOrderBinding.source).orderPolicy = static_cast<Action::Types::Binding::ChordOrderPolicy>(0xFF);
    invalidOrderDefinition.bindings.push_back(std::move(invalidOrderBinding));
    const auto invalidOrderMap = Action::Map::create(std::move(invalidOrderDefinition));
    static_cast<void>(context.expectEq("invalid chord order policy is rejected", Code::InvalidArgument, invalidOrderMap.status().code()));
}

/// @brief Verifies global chord matching and gestures across devices.
void testCrossDeviceChordResolution(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("cross-device synthetic Input fixture starts", fixture.start(false, true)))
    {
        return;
    }
    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);

    // Chord selector groups and gesture state are global across matching devices.
    const auto secondDevice = fixture.source.addDevice({
        .name = "Cross-device Chord Test Device",
        .persistentKey = "cross-device-chord-test-device",
        .elements =
            {{.name = "Key A",
              .persistentKey = "cross-device-key-a",
              .identity = {.standard = Input::Standard::Key::A, .hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x04}},
              .categories = Input::Types::ControlCategory::Key,
              .kind = Input::Types::ValueKind::Boolean},
             {.name = "Key B",
              .persistentKey = "cross-device-key-b",
              .categories = Input::Types::ControlCategory::Key,
              .kind = Input::Types::ValueKind::Boolean}},
    });
    if(!context.expectTrue("second chord device is added", secondDevice.ok()))
    {
        return;
    }
    const auto secondDeviceKeyA = fixture.source.findElement(secondDevice.value(), "cross-device-key-a");
    const auto secondDeviceKeyB = fixture.source.findElement(secondDevice.value(), "cross-device-key-b");
    if(!context.expectTrue("second chord controls resolve", secondDeviceKeyA.ok() && secondDeviceKeyB.ok()))
    {
        return;
    }

    CallbackCounts globalSingleCallbacks{};
    CallbackCounts crossDeviceShortCallbacks{};
    CallbackCounts crossDeviceLongCallbacks{};
    CallbackCounts crossDeviceOrderedCallbacks{};
    CallbackCounts globalHoldCallbacks{};
    CallbackCounts globalRepeatCallbacks{};
    const Action::Types::Binding::ControlSelector standardKeyA = Action::Standard::Key::A;
    const Action::Types::Binding::ControlSelector crossDeviceKeyB =
        fixture.selector("cross-device-key-b", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const std::array<Action::Types::Binding::ControlSelector, 1> standardKeyAControl{standardKeyA};
    const std::array<Action::Types::Binding::ControlSelector, 2> crossDeviceControls{keyA, crossDeviceKeyB};
    Action::MapDefinition crossDeviceDefinition = baseDefinition(
        {{.key = "global-single", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(globalSingleCallbacks)},
         {.key = "cross-device-short", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(crossDeviceShortCallbacks)},
         {.key = "cross-device-long", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(crossDeviceLongCallbacks)},
         {.key = "cross-device-ordered", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(crossDeviceOrderedCallbacks)},
         {.key = "cross-device-scalar", .kind = Action::Types::ActionKind::Scalar},
         {.key = "cross-device-vector", .kind = Action::Types::ActionKind::Vector2},
         {.key = "global-hold", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(globalHoldCallbacks)},
         {.key = "global-repeat", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(globalRepeatCallbacks)}});
    crossDeviceDefinition.bindings.push_back(chordBinding("global-single", standardKeyAControl));
    crossDeviceDefinition.bindings.push_back(chordBinding("cross-device-short", std::span{&keyA, 1}));
    crossDeviceDefinition.bindings.push_back(chordBinding("cross-device-long", crossDeviceControls));
    Action::Types::Binding::Definition crossDeviceOrderedBinding = chordBinding("cross-device-ordered", crossDeviceControls);
    std::get<Action::Types::Binding::Chord>(crossDeviceOrderedBinding.source).orderPolicy = Action::Types::Binding::ChordOrderPolicy::ListedOrder;
    crossDeviceDefinition.bindings.push_back(std::move(crossDeviceOrderedBinding));
    crossDeviceDefinition.bindings.push_back(chordBinding("cross-device-scalar", crossDeviceControls));
    Action::Types::Binding::Definition crossDeviceVectorBinding = chordBinding("cross-device-vector", crossDeviceControls);
    std::get<Action::Types::Binding::Chord>(crossDeviceVectorBinding.source).target = Action::Types::ActionComponent::X;
    crossDeviceDefinition.bindings.push_back(std::move(crossDeviceVectorBinding));
    crossDeviceDefinition.bindings.push_back(
        chordBinding("global-hold", standardKeyAControl, Action::Types::Binding::Hold{Action::Types::Seconds{0.05F}}));
    crossDeviceDefinition.bindings.push_back(chordBinding(
        "global-repeat",
        standardKeyAControl,
        Action::Types::Binding::Repeat{Action::Types::Seconds{0.05F}, Action::Types::Seconds{0.05F}}));
    auto crossDeviceMapResult = Action::Map::create(std::move(crossDeviceDefinition));
    if(!context.expectTrue("cross-device chord map is valid", crossDeviceMapResult.ok()))
    {
        return;
    }
    Action::Map crossDeviceMap = std::move(crossDeviceMapResult).value();
    const auto globalSingleAction = crossDeviceMap.findAction("global-single");
    const auto crossDeviceShortAction = crossDeviceMap.findAction("cross-device-short");
    const auto crossDeviceLongAction = crossDeviceMap.findAction("cross-device-long");
    const auto crossDeviceOrderedAction = crossDeviceMap.findAction("cross-device-ordered");
    const auto crossDeviceScalarAction = crossDeviceMap.findAction("cross-device-scalar");
    const auto crossDeviceVectorAction = crossDeviceMap.findAction("cross-device-vector");
    const auto globalHoldAction = crossDeviceMap.findAction("global-hold");
    const auto globalRepeatAction = crossDeviceMap.findAction("global-repeat");
    auto crossDeviceProfile = crossDeviceMap.makeDefaultProfile();
    if(!context.expectTrue(
           "cross-device chord actions and profile resolve",
           globalSingleAction.has_value() && crossDeviceShortAction.has_value() && crossDeviceLongAction.has_value() &&
               crossDeviceOrderedAction.has_value() && crossDeviceScalarAction.has_value() && crossDeviceVectorAction.has_value() &&
               globalHoldAction.has_value() && globalRepeatAction.has_value() && crossDeviceProfile.ok()))
    {
        return;
    }
    if(!globalSingleAction.has_value() || !crossDeviceLongAction.has_value() || !crossDeviceOrderedAction.has_value() ||
       !crossDeviceScalarAction.has_value() || !crossDeviceVectorAction.has_value())
    {
        return;
    }
    const Action::Types::ActionId globalSingleId = globalSingleAction.value();
    const Action::Types::ActionId crossDeviceLongId = crossDeviceLongAction.value();
    const Action::Types::ActionId crossDeviceOrderedId = crossDeviceOrderedAction.value();
    const Action::Types::ActionId crossDeviceScalarId = crossDeviceScalarAction.value();
    const Action::Types::ActionId crossDeviceVectorId = crossDeviceVectorAction.value();
    auto crossDeviceProcessorResult = Action::Processor::create(crossDeviceMap, std::move(crossDeviceProfile).value());
    if(!context.expectTrue("cross-device chord processor is created", crossDeviceProcessorResult.ok()))
    {
        return;
    }
    Action::Processor crossDeviceProcessor = std::move(crossDeviceProcessorResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyA.value(), false));
    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyB.value(), false));
    static_cast<void>(context.expectTrue("cross-device chord baseline is processed", fixture.update(crossDeviceProcessor)));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyA.value(), true));
    const bool capturedMatchingKeys = fixture.capture();
    const std::size_t matchingKeyEvents = static_cast<std::size_t>(std::count_if(
        fixture.frame.events().begin(),
        fixture.frame.events().end(),
        [&fixture, &secondDeviceKeyA](const Input::Types::Event &event)
        {
            if(event.kind == Input::Types::EventKind::ElementChanged)
            {
                const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data);
                const auto *value = element == nullptr ? nullptr : std::get_if<bool>(&element->value);
                return value != nullptr && *value && (element->id == fixture.keyA || element->id == secondDeviceKeyA.value());
            }
            if(event.kind == Input::Types::EventKind::ControlChanged)
            {
                const auto *control = std::get_if<Input::Types::ControlEvent>(&event.data);
                return control != nullptr && control->active &&
                       (control->device == fixture.primaryDevice || control->device == secondDeviceKeyA.value().device);
            }
            return false;
        }));
    static_cast<void>(context.expectEq("both matching key events reach the Input frame", 2U, matchingKeyEvents));
    static_cast<void>(context.expectTrue("matching key frame is not discontinuous", !fixture.frame.discontinuity()));
    const std::size_t surfacedKeyEvents = static_cast<std::size_t>(std::count_if(
        fixture.frame.events().begin(),
        fixture.frame.events().end(),
        [&fixture, &secondDeviceKeyA](const Input::Types::Event &event)
        {
            if(!event.surface.isValid())
            {
                return false;
            }
            if(event.kind == Input::Types::EventKind::ElementChanged)
            {
                const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data);
                const auto *value = element == nullptr ? nullptr : std::get_if<bool>(&element->value);
                return value != nullptr && *value && (element->id == fixture.keyA || element->id == secondDeviceKeyA.value());
            }
            if(event.kind == Input::Types::EventKind::ControlChanged)
            {
                const auto *control = std::get_if<Input::Types::ControlEvent>(&event.data);
                return control != nullptr && control->active &&
                       (control->device == fixture.primaryDevice || control->device == secondDeviceKeyA.value().device);
            }
            return false;
        }));
    static_cast<void>(context.expectEq("device-wide synthetic key events have no window surface", 0U, surfacedKeyEvents));
    static_cast<void>(context.expectTrue(
        "matching single controls on both devices are processed",
        capturedMatchingKeys && crossDeviceProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}).ok()));
    const auto globalSingleBindingState = crossDeviceProcessor.bindingState({1});
    static_cast<void>(context.expectTrue(
        "global standard key binding resolves",
        globalSingleBindingState.ok() && globalSingleBindingState.value().status == Action::Types::Binding::Status::Ready));
    if(globalSingleBindingState.ok())
    {
        static_cast<void>(context.expectEq("global key binding matches both devices", 2U, globalSingleBindingState.value().matchedDeviceCount));
        static_cast<void>(context.expectEq("global key binding activates both devices", 2U, globalSingleBindingState.value().activeDeviceCount));
    }
    static_cast<void>(expectActionActive(context, crossDeviceProcessor, globalSingleId, true, "single-control chord activates globally"));
    static_cast<void>(context.expectEq("one global press is emitted for two matching devices", 1, globalSingleCallbacks.triggered));
    const auto globalSingleState = crossDeviceProcessor.bindingState({1});
    static_cast<void>(context.expectTrue(
        "single-control chord reports both matched and active devices",
        globalSingleState.ok() && globalSingleState.value().matchedDeviceCount == 2 && globalSingleState.value().activeDeviceCount == 2));
    static_cast<void>(context.expectTrue("global Hold and Repeat advance once across devices", fixture.update(crossDeviceProcessor, 0.06F)));
    static_cast<void>(context.expectEq("global Hold emits once", 1, globalHoldCallbacks.triggered));
    static_cast<void>(context.expectEq("global Repeat emits one press and one timed repeat", 2, globalRepeatCallbacks.triggered));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("one matching device releases", fixture.update(crossDeviceProcessor)));
    static_cast<void>(
        expectActionActive(context, crossDeviceProcessor, globalSingleId, true, "global single-control chord stays active on the other device"));
    static_cast<void>(context.expectEq("holding another matching device does not retrigger", 1, globalSingleCallbacks.triggered));
    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyA.value(), false));
    static_cast<void>(context.expectTrue("last matching device releases", fixture.update(crossDeviceProcessor)));
    static_cast<void>(
        expectActionActive(context, crossDeviceProcessor, globalSingleId, false, "global single-control chord releases after its last match"));

    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyB.value(), true));
    static_cast<void>(context.expectTrue("second chord member presses first on another device", fixture.update(crossDeviceProcessor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("first chord member presses second on the primary device", fixture.update(crossDeviceProcessor)));
    static_cast<void>(expectActionActive(context, crossDeviceProcessor, crossDeviceLongId, true, "AnyOrder chord activates across devices"));
    const Action::Types::ActionState *scalarState = crossDeviceProcessor.state(crossDeviceScalarId);
    const float *scalarValue = scalarState == nullptr ? nullptr : std::get_if<float>(&scalarState->value);
    static_cast<void>(context.expectTrue("cross-device chord contributes one global scalar value", scalarValue != nullptr && *scalarValue == 1.0F));
    const Action::Types::ActionState *vectorState = crossDeviceProcessor.state(crossDeviceVectorId);
    const Action::Types::Vector2 *vectorValue = vectorState == nullptr ? nullptr : std::get_if<Action::Types::Vector2>(&vectorState->value);
    static_cast<void>(context.expectTrue(
        "cross-device chord contributes one global vector value",
        vectorValue != nullptr && *vectorValue == Action::Types::Vector2{1.0F, 0.0F}));
    static_cast<void>(expectActionActive(
        context,
        crossDeviceProcessor,
        crossDeviceOrderedId,
        false,
        "ListedOrder chord rejects cross-device presses in the wrong order"));
    static_cast<void>(context.expectEq(
        "cross-device subset is shadowed by a longer chord",
        Action::Types::Binding::Status::Shadowed,
        crossDeviceProcessor.bindingStatus({2})));
    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyB.value(), false));
    static_cast<void>(context.expectTrue("cross-device longer chord releases", fixture.update(crossDeviceProcessor)));
    static_cast<void>(context.expectEq(
        "cross-device subset remains shadowed until its controls release",
        Action::Types::Binding::Status::Shadowed,
        crossDeviceProcessor.bindingStatus({2})));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("cross-device subset controls release", fixture.update(crossDeviceProcessor)));
    static_cast<void>(context.expectEq(
        "cross-device subset becomes available after full release",
        Action::Types::Binding::Status::Ready,
        crossDeviceProcessor.bindingStatus({2})));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("listed-order first selector presses on the primary device", fixture.update(crossDeviceProcessor)));
    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyB.value(), true));
    static_cast<void>(context.expectTrue("listed-order second selector presses on another device", fixture.update(crossDeviceProcessor)));
    static_cast<void>(
        expectActionActive(context, crossDeviceProcessor, crossDeviceOrderedId, true, "ListedOrder chord activates across devices"));
    static_cast<void>(context.expectEq("ordered chord emits one global press", 1, crossDeviceOrderedCallbacks.triggered));

    static_cast<void>(fixture.source.setAbsoluteValue(secondDeviceKeyA.value(), true));
    static_cast<void>(context.expectTrue("alternate trigger control becomes active", fixture.update(crossDeviceProcessor, 0.0F)));
    static_cast<void>(context.expectTrue("one matching device disconnects", fixture.source.removeDevice(secondDevice.value()).ok()));
    static_cast<void>(context.expectTrue("disconnect is processed without releasing the global chord", fixture.update(crossDeviceProcessor, 0.0F)));
    static_cast<void>(expectActionActive(
        context,
        crossDeviceProcessor,
        globalSingleId,
        true,
        "global single-control chord stays active on a remaining device"));
    static_cast<void>(context.expectTrue("remaining device advances the shared Hold timer", fixture.update(crossDeviceProcessor, 0.06F)));
    static_cast<void>(context.expectEq("global Hold still fires once for the second activation", 2, globalHoldCallbacks.triggered));
    static_cast<void>(context.expectEq(
        "global Hold reports a connected replacement control after disconnect",
        fixture.primaryDevice,
        globalHoldCallbacks.lastTriggerControl.device));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("remaining device releases its chord control", fixture.update(crossDeviceProcessor)));
}
