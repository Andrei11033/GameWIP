/// @file action_scope_test.inl
/// @brief Verifies window-surface isolation and device-wide Action scope.
void testUpdateScopes(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    constexpr Input::Types::SurfaceId mainSurface{101};
    constexpr Input::Types::SurfaceId toolSurface{202};
    const Action::Types::Binding::ControlSelector keyA =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const Action::Types::Binding::ControlSelector axis = fixture.selector("axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    Action::MapDefinition definition = baseDefinition(
        {{.key = "game.jump", .kind = Action::Types::ActionKind::Button}, {.key = "game.axis", .kind = Action::Types::ActionKind::Scalar}});
    definition.bindings.push_back(chordBinding("game.jump", std::span{&keyA, 1}));
    definition.bindings.push_back({.actionKey = "game.axis", .source = valueBinding(axis)});
    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("scoped map is created", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto jump = map.findAction("game.jump");
    const auto gameAxis = map.findAction("game.axis");
    auto mainProfile = map.makeDefaultProfile();
    auto toolProfile = map.makeDefaultProfile();
    if(!context.expectTrue("scoped processors have valid profiles", jump.has_value() && gameAxis.has_value() && mainProfile.ok() && toolProfile.ok()) ||
       !jump.has_value() || !gameAxis.has_value())
    {
        return;
    }
    const Action::Types::ActionId jumpId = jump.value();
    const Action::Types::ActionId gameAxisId = gameAxis.value();
    auto mainProcessorResult = Action::Processor::create(map, std::move(mainProfile).value());
    auto toolProcessorResult = Action::Processor::create(map, std::move(toolProfile).value());
    if(!context.expectTrue("main and tool processors are created", mainProcessorResult.ok() && toolProcessorResult.ok()))
    {
        return;
    }
    Action::Processor mainProcessor = std::move(mainProcessorResult).value();
    Action::Processor toolProcessor = std::move(toolProcessorResult).value();
    const Action::Types::UpdateScope mainScope{.surface = mainSurface, .includeDeviceWide = true};
    const Action::Types::UpdateScope toolScope{.surface = toolSurface, .includeDeviceWide = false};

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false, mainSurface));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.capture());
    static_cast<void>(context.expectTrue(
        "baseline frame updates both scoped processors",
        mainProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, mainScope).ok() &&
            toolProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, toolScope).ok()));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true, mainSurface));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.75F));
    static_cast<void>(fixture.capture());
    static_cast<void>(context.expectTrue(
        "surface and global input update the main processor",
        mainProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, mainScope).ok()));
    const Action::Types::ActionState *toolJumpState = toolProcessor.state(jumpId);
    const Action::Types::ActionState *toolAxisState = toolProcessor.state(gameAxisId);
    static_cast<void>(context.expectTrue(
        "tool scope ignores main-window and device-wide input",
        toolProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, toolScope).ok() && toolJumpState != nullptr &&
            toolAxisState != nullptr && !toolJumpState->active && !toolAxisState->active));
    const Action::Types::ActionState *mainJumpState = mainProcessor.state(jumpId);
    const Action::Types::ActionState *mainAxisState = mainProcessor.state(gameAxisId);
    const auto *mainAxisValue = mainAxisState == nullptr ? nullptr : std::get_if<float>(&mainAxisState->value);
    static_cast<void>(context.expectTrue(
        "main scope includes device-wide input by policy",
        mainJumpState != nullptr && mainJumpState->active && mainAxisValue != nullptr && std::fabs(*mainAxisValue - 0.75F) < 0.0001F));

    static_cast<void>(fixture.source.invalidate(fixture.keyA, mainSurface));
    static_cast<void>(fixture.capture());
    static_cast<void>(mainProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, mainScope));
    static_cast<void>(toolProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, toolScope));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false, toolSurface));
    static_cast<void>(fixture.capture());
    static_cast<void>(mainProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, mainScope));
    static_cast<void>(toolProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, toolScope));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true, toolSurface));
    static_cast<void>(fixture.capture());
    static_cast<void>(mainProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, mainScope));
    static_cast<void>(toolProcessor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}, toolScope));
    mainJumpState = mainProcessor.state(jumpId);
    toolJumpState = toolProcessor.state(jumpId);
    static_cast<void>(context.expectTrue(
        "tool-window input cannot reactivate gameplay actions",
        mainJumpState != nullptr && toolJumpState != nullptr && !mainJumpState->active && toolJumpState->active));
}
