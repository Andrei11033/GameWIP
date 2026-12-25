/// @file action_profile_test.inl
/// @brief Verifies map validation and profile editing.
void testProfiles(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    Action::Types::Binding::Definition defaultBinding = chordBinding("player.fire", std::span{&keyA, 1});

    Action::MapDefinition definition = baseDefinition({{.key = "player.fire", .kind = Action::Types::ActionKind::Button}});
    definition.bindings.push_back(defaultBinding);
    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("valid map is created", mapResult.ok()))
    {
        return;
    }

    Action::Map &map = mapResult.value();
    const auto fire = map.findAction("player.fire");
    const auto gameplay = map.findContext("gameplay");
    static_cast<void>(context.expectTrue("stable map keys resolve to runtime IDs", fire.has_value() && gameplay.has_value()));
    static_cast<void>(context.expectFalse("unknown action key does not resolve", map.findAction("player.unknown").has_value()));

    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue("default profile is created", profileResult.ok()))
    {
        return;
    }
    Action::Profile profile = std::move(profileResult).value();
    static_cast<void>(context.expectEq("default binding is copied into profile", std::size_t{1}, profile.bindings().size()));

    const auto fireBindings = profile.findBindingsForAction("player.fire");
    static_cast<void>(context.expectTrue(
        "profile lookup returns bindings for an action",
        fireBindings.ok() && fireBindings.value().size() == 1 && fireBindings.value()[0] == profile.bindings()[0].id));
    const auto missingBindings = profile.findBindingsForAction("player.missing");
    static_cast<void>(
        context.expectTrue("profile lookup returns an empty list for an unbound action", missingBindings.ok() && missingBindings.value().empty()));
    const Action::Profile invalidProfile{};
    static_cast<void>(context.expectEq(
        "profile lookup reports an invalid profile",
        Code::NotOpen,
        invalidProfile.findBindingsForAction("player.fire").status().code()));

    const std::array displayControls{
        Action::Types::Binding::ControlSelector{Action::Standard::Key::Escape},
        Action::Types::Binding::ControlSelector{Action::Standard::Mouse::Left},
        Action::Types::Binding::ControlSelector{Input::Standard::Generic::axis(1)},
    };
    static_cast<void>(context.expectEq(
        "control labels cover standard and device-local generic controls",
        std::string{"Escape + Mouse Left + Axis 1"},
        Action::controlsToString(displayControls)));
    const std::array vendorFilteredControl{
        Action::Types::Binding::ControlSelector::matching({.vendorId = 0x054C}, {.standard = Action::Standard::Gamepad::Capture}),
    };
    static_cast<void>(context.expectEq(
        "control labels show the selected vendor without inventing a product ID",
        std::string{"Gamepad Capture @ VID 054C"},
        Action::controlsToString(vendorFilteredControl)));
    const std::array detailedControl{
        Action::Types::Binding::ControlSelector::matching(
            {
                .origin = Input::Types::DeviceOrigin::Physical,
                .categories = Input::Types::DeviceCategory::Sensor,
                .singleDevice = true,
            },
            {
                .hid = Input::Types::HidControlId{.usagePage = 0x01, .usage = 0x02, .collection = 3, .reportId = 4, .component = 1},
                .controlKind = Input::Types::ControlKind::Axis,
                .valueKind = Input::Types::ValueKind::Vector3F32,
                .reporting = Input::Types::ReportingMode::Relative,
                .singleControl = true,
            }),
    };
    static_cast<void>(context.expectEq(
        "control labels retain HID identity and selector filters",
        std::string{
            "HID 0x0001:0x0002 collection 3 report 4 component 1 (Axis, Vector3F32, Relative, unique control) @ Physical, Sensor, unique device"},
        Action::controlsToString(detailedControl)));

    auto builder = profile.bind("player.fire");
    auto movedBuilder = std::move(builder);
    const auto added = movedBuilder.chord(std::span{&keyA, 1}).commit();
    if(!context.expectTrue("fluent builder commits a binding", added.ok() && added.value().isValid()))
    {
        return;
    }
    static_cast<void>(context.expectEq("profile retains both bindings", std::size_t{2}, profile.bindings().size()));

    Action::Profile portableSource = profile;
    const Action::Types::Binding::Id originalSecondId = portableSource.bindings().back().id;
    static_cast<void>(portableSource.setBindingEnabled(originalSecondId, false));
    static_cast<void>(portableSource.removeBinding(portableSource.bindings().front().id));
    const auto portableData = portableSource.data();
    bool portableRoundTrip = false;
    if(portableData.ok())
    {
        const auto restored = map.makeProfile(portableData.value());
        portableRoundTrip = restored.ok() && restored.value().bindings().size() == 1 && restored.value().bindings().front().id != originalSecondId &&
                            !restored.value().bindings().front().enabled;
    }
    static_cast<void>(context.expectTrue("portable profile data omits runtime IDs and preserves enabled state", portableRoundTrip));

    const auto disabled = profile.setBindingEnabled(added.value(), false);
    if(!context.expectTrue("binding can be disabled", disabled.ok() && !profile.bindings().back().enabled))
    {
        return;
    }
    static_cast<void>(context.expectTrue("binding can be re-enabled", profile.setBindingEnabled(added.value(), true).ok()));

    auto copy = profile;
    const auto copyBinding = copy.addBinding(chordBinding("player.fire", std::span{&keyA, 1}));
    static_cast<void>(context.expectTrue("profile copy can be edited", copyBinding.ok()));
    static_cast<void>(context.expectEq("profile edits do not mutate a copy", std::size_t{2}, profile.bindings().size()));
    static_cast<void>(context.expectEq("copied profile owns its edit", std::size_t{3}, copy.bindings().size()));

    const auto removed = profile.removeBinding(added.value());
    static_cast<void>(context.expectTrue("binding can be removed", removed.ok() && profile.bindings().size() == 1));

    auto processorResult = Action::Processor::create(map, profile);
    if(!context.expectTrue("profile processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("profile processor baseline is processed", fixture.update(processor)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("profile binding activates", fixture.update(processor)));
    const auto fireAction = map.findAction("player.fire");
    if(!context.expectTrue("profile action resolves", fireAction.has_value()) || !fireAction.has_value())
    {
        return;
    }
    static_cast<void>(expectActionActive(context, processor, *fireAction, true, "profile action is active"));
    const auto activeBindingState = processor.bindingState({1});
    static_cast<void>(context.expectTrue(
        "binding state exposes live device activity",
        activeBindingState.ok() && activeBindingState.value().status == Action::Types::Binding::Status::Ready && activeBindingState.value().active &&
            activeBindingState.value().activeDeviceCount == 1));
    static_cast<void>(context.expectEq("binding state reports missing IDs", Code::NotFound, processor.bindingState({999}).status().code()));

    Action::Profile unchangedProfile = processor.profile();
    static_cast<void>(context.expectTrue("unchanged profile reapplies", processor.applyProfile(std::move(unchangedProfile)).ok()));
    static_cast<void>(expectActionActive(context, processor, *fireAction, true, "unchanged binding retains runtime state"));

    Action::Profile disabledProfile = processor.profile();
    static_cast<void>(context.expectTrue("profile binding can be disabled for apply", disabledProfile.setBindingEnabled({1}, false).ok()));
    static_cast<void>(context.expectTrue("edited profile applies", processor.applyProfile(std::move(disabledProfile)).ok()));
    static_cast<void>(
        context.expectEq("disabled binding status updates immediately", Action::Types::Binding::Status::Disabled, processor.bindingStatus({1})));
    const auto disabledBindingState = processor.bindingState({1});
    static_cast<void>(context.expectTrue(
        "disabled binding state is inactive",
        disabledBindingState.ok() && disabledBindingState.value().status == Action::Types::Binding::Status::Disabled &&
            !disabledBindingState.value().active));
    static_cast<void>(expectActionActive(context, processor, *fireAction, false, "disabled binding releases immediately"));

    Action::Profile enabledProfile = processor.profile();
    static_cast<void>(context.expectTrue("profile binding can be re-enabled for apply", enabledProfile.setBindingEnabled({1}, true).ok()));
    static_cast<void>(context.expectTrue("re-enabled profile applies", processor.applyProfile(std::move(enabledProfile)).ok()));
    static_cast<void>(
        context.expectEq("re-enabled binding resolves immediately", Action::Types::Binding::Status::Ready, processor.bindingStatus({1})));
    static_cast<void>(expectActionActive(context, processor, *fireAction, true, "held input is restored immediately"));

    const auto unknownAction = profile.addBinding(chordBinding("missing.action", std::span{&keyA, 1}));
    static_cast<void>(context.expectEq("unknown binding action is rejected", Code::NotFound, unknownAction.status().code()));

    Action::MapDefinition duplicate = baseDefinition({{.key = "player.fire"}, {.key = "player.fire"}});
    const auto duplicateResult = Action::Map::create(std::move(duplicate));
    static_cast<void>(context.expectEq("duplicate action keys are rejected", Code::AlreadyExists, duplicateResult.status().code()));

    Action::MapDefinition invalidBinding = baseDefinition({{.key = "player.fire", .kind = Action::Types::ActionKind::Button}});
    invalidBinding.bindings.push_back(chordBinding("missing.action", std::span{&keyA, 1}));
    const auto invalidBindingResult = Action::Map::create(std::move(invalidBinding));
    static_cast<void>(context.expectEq("map rejects bindings for unknown actions", Code::NotFound, invalidBindingResult.status().code()));

    Action::MapDefinition invalidChordScale = baseDefinition({{.key = "player.fire", .kind = Action::Types::ActionKind::Button}});
    Action::Types::Binding::Chord chordWithInvalidScale{};
    chordWithInvalidScale.controls.push_back(keyA);
    chordWithInvalidScale.scale = std::numeric_limits<float>::quiet_NaN();
    invalidChordScale.bindings.push_back({
        .actionKey = "player.fire",
        .source = std::move(chordWithInvalidScale),
    });
    const auto invalidChordScaleResult = Action::Map::create(std::move(invalidChordScale));
    static_cast<void>(context.expectEq("map rejects a non-finite chord scale", Code::InvalidArgument, invalidChordScaleResult.status().code()));

    Action::MapDefinition invalidThresholdScale = baseDefinition({{.key = "axis.high", .kind = Action::Types::ActionKind::Button}});
    invalidThresholdScale.bindings.push_back({
        .actionKey = "axis.high",
        .source =
            Action::Types::Binding::Threshold{
                .control = fixture.selector("axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32),
                .scale = std::numeric_limits<float>::infinity(),
            },
    });
    const auto invalidThresholdScaleResult = Action::Map::create(std::move(invalidThresholdScale));
    static_cast<void>(
        context.expectEq("map rejects a non-finite threshold scale", Code::InvalidArgument, invalidThresholdScaleResult.status().code()));

    profile.clearBindings();
    static_cast<void>(context.expectTrue("profile can clear all bindings", profile.bindings().empty()));
}
