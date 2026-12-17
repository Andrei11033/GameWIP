/// @file action_value_test.inl
/// @brief Verifies value processing, aggregation, and text callbacks.
void testValuesAndText(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    Input::Types::ElementId secondaryAxis{};
    if(!context.expectTrue("second logical device is added", fixture.addSecondaryAxis("action-test-device-two", "axis-secondary", secondaryAxis)))
    {
        return;
    }
    static_cast<void>(fixture.capture());

    CallbackCounts moveCallbacks{};
    CallbackCounts relativeCallbacks{};
    CallbackCounts genericCallbacks{};
    CallbackCounts textCallbacks{};

    const Action::Types::Binding::ControlSelector axis = fixture.selector("axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    const Action::Types::Binding::ControlSelector axisSecond =
        fixture.selector("axis-second", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    const Action::Types::Binding::ControlSelector axisSecondary =
        fixture.selector("axis-secondary", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    const Action::Types::Binding::ControlSelector relative =
        fixture.selector("relative-axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32, Input::Types::ReportingMode::Relative);
    const Action::Types::Binding::ControlSelector vector =
        fixture.selector("vector-value", Input::Types::ControlKind::Unknown, Input::Types::ValueKind::Vector3F32);

    Action::ActionDefinition move{
        .key = "player.move",
        .kind = Action::Types::ActionKind::Scalar,
        .settings = {.clampValue = false, .activationThreshold = 0.49F},
        .callbacks = callbacks(moveCallbacks),
    };
    Action::ActionDefinition look{
        .key = "camera.delta",
        .kind = Action::Types::ActionKind::Scalar,
        .settings = {.clampValue = false, .activationThreshold = 0.5F},
        .callbacks = callbacks(relativeCallbacks),
    };
    Action::ActionDefinition rawValue{
        .key = "sensor.value",
        .kind = Action::Types::ActionKind::Value,
        .callbacks = callbacks(genericCallbacks),
    };
    Action::ActionDefinition text{
        .key = "text.input",
        .kind = Action::Types::ActionKind::Text,
        .callbacks = callbacks(textCallbacks),
    };

    Action::MapDefinition definition = baseDefinition({std::move(move), std::move(look), std::move(rawValue), std::move(text)});
    definition.bindings.push_back({
        .actionKey = "player.move",
        .contextKey = "gameplay",
        .source = valueBinding(axis),
    });
    definition.bindings.push_back({
        .actionKey = "player.move",
        .contextKey = "gameplay",
        .source = valueBinding(axisSecond),
    });
    definition.bindings.push_back({
        .actionKey = "player.move",
        .contextKey = "gameplay",
        .source = valueBinding(axisSecondary),
    });
    definition.bindings.push_back({
        .actionKey = "camera.delta",
        .contextKey = "gameplay",
        .source = valueBinding(relative),
    });
    definition.bindings.push_back({
        .actionKey = "sensor.value",
        .contextKey = "gameplay",
        .source = valueBinding(vector),
    });
    definition.bindings.push_back({
        .actionKey = "text.input",
        .contextKey = "gameplay",
        .source = Action::Types::Binding::Text{.surface = Input::Types::SurfaceId{7}},
    });

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("value and text map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto moveAction = map.findAction("player.move");
    const auto lookAction = map.findAction("camera.delta");
    const auto genericAction = map.findAction("sensor.value");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue(
           "value action IDs resolve",
           moveAction.has_value() && lookAction.has_value() && genericAction.has_value() && profileResult.ok()))
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("value processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();
    static_cast<void>(context.expectTrue("active Text binding requests text events", processor.wantsTextInput()));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.25F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axisSecond, 0.25F));
    static_cast<void>(fixture.source.setAbsoluteValue(secondaryAxis, 0.4F));
    static_cast<void>(fixture.source.addRelativeDelta(fixture.relativeAxis, 1.25F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.vectorValue, Input::Types::Vector3F32{1.0F, 2.0F, 3.0F}));
    static_cast<void>(fixture.source.commitText(Input::Types::SurfaceId{7}, "hello"));
    static_cast<void>(context.expectTrue("absolute, relative, vector, and text events process", fixture.update(processor)));

    const Action::Types::ActionState *moveState = processor.state(*moveAction);
    const auto *moveValue = moveState == nullptr ? nullptr : std::get_if<float>(&moveState->value);
    static_cast<void>(context.expectTrue(
        "contributions sum per device before strongest-device selection",
        moveValue != nullptr && std::fabs(*moveValue - 0.5F) < 0.0001F));
    static_cast<void>(expectActionActive(context, processor, *moveAction, true, "scalar action activates above its threshold"));
    static_cast<void>(context.expectTrue(
        "scalar value callback reports the combined value",
        moveCallbacks.valuesChanged != 0 && std::get_if<float>(&moveCallbacks.lastActionValue) != nullptr &&
            std::fabs(*std::get_if<float>(&moveCallbacks.lastActionValue) - 0.5F) < 0.0001F));

    const Action::Types::ActionState *lookState = processor.state(*lookAction);
    const auto *relativeValue = lookState == nullptr ? nullptr : std::get_if<float>(&lookState->value);
    static_cast<void>(context.expectTrue("relative input contributes its current frame delta", relativeValue != nullptr && *relativeValue == 1.25F));
    const Action::Types::ActionState *genericState = processor.state(*genericAction);
    const auto *genericValue = genericState == nullptr ? nullptr : std::get_if<Input::Types::Vector3F32>(&genericState->value);
    static_cast<void>(context.expectTrue(
        "generic Value action preserves an unhandled vector value",
        genericValue != nullptr && *genericValue == Input::Types::Vector3F32{1.0F, 2.0F, 3.0F}));
    static_cast<void>(context.expectTrue("text action receives committed UTF-8", textCallbacks.textReceived == 1 && textCallbacks.text == "hello"));

    static_cast<void>(context.expectTrue("next frame processes without new relative reports", fixture.update(processor)));
    lookState = processor.state(*lookAction);
    relativeValue = lookState == nullptr ? nullptr : std::get_if<float>(&lookState->value);
    static_cast<void>(context.expectTrue("relative contribution resets instead of accumulating", relativeValue != nullptr && *relativeValue == 0.0F));

    const Action::Types::Binding::ControlSelector ambiguousAxis = Action::Types::Binding::ControlSelector::matching(
        {},
        {
            .controlKind = Input::Types::ControlKind::Axis,
            .valueKind = Input::Types::ValueKind::Float32,
            .singleControl = true,
        });
    Action::MapDefinition ambiguousValueDefinition = baseDefinition({{.key = "ambiguous.value", .kind = Action::Types::ActionKind::Value}});
    ambiguousValueDefinition.bindings.push_back({
        .actionKey = "ambiguous.value",
        .contextKey = "gameplay",
        .source = valueBinding(ambiguousAxis),
    });
    auto ambiguousValueMapResult = Action::Map::create(std::move(ambiguousValueDefinition));
    if(!context.expectTrue("ambiguous value map is valid", ambiguousValueMapResult.ok()))
    {
        return;
    }
    Action::Map ambiguousValueMap = std::move(ambiguousValueMapResult).value();
    const auto ambiguousValueAction = ambiguousValueMap.findAction("ambiguous.value");
    auto ambiguousValueProfile = ambiguousValueMap.makeDefaultProfile();
    if(!context.expectTrue("ambiguous value profile is created", ambiguousValueAction.has_value() && ambiguousValueProfile.ok()))
    {
        return;
    }
    auto ambiguousValueProcessorResult = Action::Processor::create(ambiguousValueMap, std::move(ambiguousValueProfile).value());
    if(!context.expectTrue("ambiguous value processor is created", ambiguousValueProcessorResult.ok()))
    {
        return;
    }
    Action::Processor ambiguousValueProcessor = std::move(ambiguousValueProcessorResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(secondaryAxis, 0.8F));
    static_cast<void>(context.expectTrue("ambiguous value input is processed", fixture.update(ambiguousValueProcessor)));
    static_cast<void>(context.expectEq(
        "value binding reports ambiguous controls",
        Action::Types::Binding::Status::Ambiguous,
        ambiguousValueProcessor.bindingStatus({1})));
    const Action::Types::ActionState *ambiguousValueState = ambiguousValueProcessor.state(*ambiguousValueAction);
    static_cast<void>(context.expectTrue(
        "ambiguous raw values are not exposed by the action",
        ambiguousValueState != nullptr && std::holds_alternative<std::monostate>(ambiguousValueState->value)));

    static_cast<void>(context.expectTrue("primary synthetic device disconnects", fixture.source.removeDevice(fixture.primaryDevice).ok()));
    static_cast<void>(context.expectTrue("device disconnect is processed", fixture.update(processor)));
    genericState = processor.state(*genericAction);
    static_cast<void>(context.expectTrue(
        "generic value state clears on device disconnect",
        genericState != nullptr && std::holds_alternative<std::monostate>(genericState->value)));
}

/// @brief Keeps large numeric mappings finite and preserves radial direction.
void testNumericMappingLimits(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    Action::Types::Binding::ValueSettings scalarSettings{};
    scalarSettings.curveExponent = 4.0F;
    scalarSettings.scale = std::numeric_limits<float>::max();
    Action::Types::Binding::ValueSettings radialSettings{};
    radialSettings.deadzone = Action::Types::Binding::DeadzoneMode::Radial;

    const Action::Types::Binding::ControlSelector axis = fixture.selector("axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    const Action::Types::Binding::ControlSelector vector = Action::Types::Binding::ControlSelector::matching(
        {},
        {
            .persistentKey = "vector-value",
            .valueKind = Input::Types::ValueKind::Vector3F32,
            .singleControl = true,
        });
    Action::MapDefinition definition = baseDefinition({
        {.key = "numeric.large", .kind = Action::Types::ActionKind::Scalar, .settings = {.clampValue = false}},
        {.key = "numeric.radial", .kind = Action::Types::ActionKind::Scalar, .settings = {.clampValue = false}},
    });
    definition.bindings.push_back({
        .actionKey = "numeric.large",
        .contextKey = "gameplay",
        .source =
            Action::Types::Binding::Value{
                .control = axis,
                .settings = scalarSettings,
            },
    });
    definition.bindings.push_back({
        .actionKey = "numeric.radial",
        .contextKey = "gameplay",
        .source =
            Action::Types::Binding::Value{
                .control = vector,
                .settings = radialSettings,
            },
    });

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("numeric limits map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    const auto largeAction = map.findAction("numeric.large");
    const auto radialAction = map.findAction("numeric.radial");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue("numeric limit actions and profile resolve", largeAction.has_value() && radialAction.has_value() && profileResult.ok()))
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("numeric limit processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();

    const float maximum = std::numeric_limits<float>::max();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, maximum));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.vectorValue, Input::Types::Vector3F32{maximum, maximum, 0.0F}));
    static_cast<void>(context.expectTrue("large numeric samples process", fixture.update(processor)));

    const Action::Types::ActionState *largeState = processor.state(*largeAction);
    const float *largeValue = largeState == nullptr ? nullptr : std::get_if<float>(&largeState->value);
    static_cast<void>(context.expectTrue(
        "scalar curve overflow saturates to a finite value",
        largeValue != nullptr && std::isfinite(*largeValue) && *largeValue == maximum));
    const Action::Types::ActionState *radialState = processor.state(*radialAction);
    const float *radialValue = radialState == nullptr ? nullptr : std::get_if<float>(&radialState->value);
    static_cast<void>(context.expectTrue(
        "radial mapping preserves direction for large vectors",
        radialValue != nullptr && std::isfinite(*radialValue) && std::fabs(*radialValue - 0.70710678F) < 0.0001F));
}
