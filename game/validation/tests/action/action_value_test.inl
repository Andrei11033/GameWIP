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
    const Action::Types::Binding::ControlSelector quaternion =
        fixture.selector("quaternion-value", Input::Types::ControlKind::Unknown, Input::Types::ValueKind::QuaternionF32);
    const Action::Types::Binding::ControlSelector spatial =
        fixture.selector("spatial-value", Input::Types::ControlKind::Unknown, Input::Types::ValueKind::Spatial);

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
        .source = valueBinding(axis),
    });
    definition.bindings.push_back({
        .actionKey = "player.move",
        .source = valueBinding(axisSecond),
    });
    definition.bindings.push_back({
        .actionKey = "player.move",
        .source = valueBinding(axisSecondary),
    });
    definition.bindings.push_back({
        .actionKey = "camera.delta",
        .source = valueBinding(relative),
    });
    definition.bindings.push_back({
        .actionKey = "sensor.value",
        .source =
            Action::Types::Binding::Chord{
                .controls = {fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean)},
                .gesture = Action::Types::Binding::Press{},
            },
    });
    definition.bindings.push_back({
        .actionKey = "sensor.value",
        .source = valueBinding(vector),
    });
    definition.bindings.push_back({
        .actionKey = "sensor.value",
        .source = valueBinding(quaternion),
    });
    definition.bindings.push_back({
        .actionKey = "sensor.value",
        .source = valueBinding(spatial),
    });
    definition.bindings.push_back({
        .actionKey = "text.input",
        .source = Action::Types::Binding::Text{},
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
           moveAction.has_value() && lookAction.has_value() && genericAction.has_value() && profileResult.ok()) ||
       !moveAction.has_value() || !lookAction.has_value() || !genericAction.has_value())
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
    static_cast<void>(context.expectTrue(
        "text callbacks receive their runtime surface",
        textCallbacks.textReceived == 1 && textCallbacks.lastTextSurface == Input::Types::SurfaceId{7}));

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

    const Input::Types::QuaternionF32 quaternionSample{0.1F, 0.2F, 0.3F, 0.9F};
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.quaternionValue, quaternionSample));
    static_cast<void>(context.expectTrue("quaternion input processes", fixture.update(processor)));
    genericState = processor.state(*genericAction);
    const auto *genericQuaternion = genericState == nullptr ? nullptr : std::get_if<Input::Types::QuaternionF32>(&genericState->value);
    static_cast<void>(context.expectTrue(
        "generic Value action preserves the full quaternion observation",
        genericQuaternion != nullptr && *genericQuaternion == quaternionSample));

    Input::Types::Spatial spatialSample{
        .position = {4.0, 5.0, 6.0},
        .orientation = {0.0, 0.0, 0.0, 1.0},
        .referenceSpace = Input::Types::SpaceId{1},
        .positionValid = true,
        .orientationValid = true,
        .positionTracked = true,
        .orientationTracked = true,
    };
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.spatialValue, spatialSample));
    static_cast<void>(context.expectTrue("spatial sensor value processes", fixture.update(processor)));
    genericState = processor.state(*genericAction);
    const auto *genericSpatial = genericState == nullptr ? nullptr : std::get_if<Input::Types::Spatial>(&genericState->value);
    static_cast<void>(context.expectTrue(
        "generic Value action preserves the full Spatial observation",
        genericSpatial != nullptr && *genericSpatial == spatialSample));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(context.expectTrue("Boolean control reports through a raw Value action", fixture.update(processor)));
    genericState = processor.state(*genericAction);
    const auto *rawButtonPressed = genericState == nullptr ? nullptr : std::get_if<bool>(&genericState->value);
    static_cast<void>(
        context.expectTrue("raw Boolean state follows the press", rawButtonPressed != nullptr && *rawButtonPressed && genericState->active));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(context.expectTrue("Boolean release reports through a raw Value action", fixture.update(processor)));
    genericState = processor.state(*genericAction);
    const auto *rawButtonReleased = genericState == nullptr ? nullptr : std::get_if<bool>(&genericState->value);
    static_cast<void>(
        context.expectTrue("raw Boolean state follows the release", rawButtonReleased != nullptr && !*rawButtonReleased && !genericState->active));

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
    if(!context.expectTrue("ambiguous value profile is created", ambiguousValueAction.has_value() && ambiguousValueProfile.ok()) ||
       !ambiguousValueAction.has_value())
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

    InputFixture sourceDetailFixture;
    if(!context.expectTrue("source-detail Input fixture starts", sourceDetailFixture.start(true)))
    {
        return;
    }

    CallbackCounts sourceDetailCallbacks{};
    Action::ActionDefinition sourceDetailAction{
        .key = "camera.delta",
        .kind = Action::Types::ActionKind::Scalar,
        .settings = {.clampValue = false, .activationThreshold = 0.49F},
        .callbacks = callbacks(sourceDetailCallbacks),
    };
    Action::MapDefinition sourceDetailDefinition = baseDefinition({std::move(sourceDetailAction)});
    sourceDetailDefinition.bindings.push_back({
        .actionKey = "camera.delta",
        .source = valueBinding(
            sourceDetailFixture
                .selector("relative-axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32, Input::Types::ReportingMode::Relative)),
    });

    auto sourceDetailMapResult = Action::Map::create(std::move(sourceDetailDefinition));
    if(!context.expectTrue("source-detail relative map is valid", sourceDetailMapResult.ok()))
    {
        return;
    }
    Action::Map sourceDetailMap = std::move(sourceDetailMapResult).value();
    const auto sourceDetailActionId = sourceDetailMap.findAction("camera.delta");
    auto sourceDetailProfile = sourceDetailMap.makeDefaultProfile();
    if(!context.expectTrue("source-detail relative action and profile resolve", sourceDetailActionId.has_value() && sourceDetailProfile.ok()) ||
       !sourceDetailActionId.has_value())
    {
        return;
    }
    auto sourceDetailProcessorResult = Action::Processor::create(sourceDetailMap, std::move(sourceDetailProfile).value());
    if(!context.expectTrue("source-detail relative processor is created", sourceDetailProcessorResult.ok()))
    {
        return;
    }
    Action::Processor sourceDetailProcessor = std::move(sourceDetailProcessorResult).value();
    static_cast<void>(sourceDetailFixture.source.addRelativeDelta(sourceDetailFixture.relativeAxis, 0.75F));
    static_cast<void>(sourceDetailFixture.source.addRelativeDelta(sourceDetailFixture.relativeAxis, -0.25F));
    static_cast<void>(context.expectTrue("source-detail relative reports process", sourceDetailFixture.update(sourceDetailProcessor)));

    const Action::Types::ActionState *sourceDetailState = sourceDetailProcessor.state(*sourceDetailActionId);
    const auto *sourceDetailValue = sourceDetailState == nullptr ? nullptr : std::get_if<float>(&sourceDetailState->value);
    static_cast<void>(context.expectTrue(
        "relative reports use the accumulated frame delta without transient activation",
        sourceDetailValue != nullptr && std::fabs(*sourceDetailValue - 0.5F) < 0.0001F && sourceDetailState->active &&
            sourceDetailCallbacks.activated == 1 && sourceDetailCallbacks.deactivated == 0));
}

/// @brief Restores captured absolute state after profile edits and device reconnects.
void testAbsoluteStateResynchronization(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    const Input::Types::Vector3F32 vectorSample{1.0F, -2.0F, 3.0F};
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.75F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.vectorValue, vectorSample));
    if(!context.expectTrue("current controls are captured", fixture.capture()))
    {
        return;
    }

    const Input::Types::ControlIdentity axisIdentity{.hid = Input::Types::HidControlId{.usagePage = 0x01, .usage = 0x30}};
    const Input::Types::ControlState *axisSnapshot = fixture.frame.findControlState(fixture.primaryDevice, axisIdentity);
    const float *expectedScalar = axisSnapshot == nullptr ? nullptr : std::get_if<float>(&axisSnapshot->value);
    if(!context.expectTrue("absolute axis snapshot is available", expectedScalar != nullptr))
    {
        return;
    }
    const float initialScalar = *expectedScalar;

    CallbackCounts buttonCallbacks{};
    Action::MapDefinition definition = baseDefinition({
        {.key = "state.button", .kind = Action::Types::ActionKind::Button, .callbacks = callbacks(buttonCallbacks)},
        {.key = "state.scalar", .kind = Action::Types::ActionKind::Scalar, .settings = {.clampValue = false}},
        {.key = "state.raw-button", .kind = Action::Types::ActionKind::Value},
        {.key = "state.raw-vector", .kind = Action::Types::ActionKind::Value},
    });
    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("state resynchronization map is valid", mapResult.ok()))
    {
        return;
    }

    Action::Map map = std::move(mapResult).value();
    const auto buttonAction = map.findAction("state.button");
    const auto scalarAction = map.findAction("state.scalar");
    const auto rawButtonAction = map.findAction("state.raw-button");
    const auto rawVectorAction = map.findAction("state.raw-vector");
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue(
           "state resynchronization actions and profile resolve",
           buttonAction.has_value() && scalarAction.has_value() && rawButtonAction.has_value() && rawVectorAction.has_value() &&
               profileResult.ok()) ||
       !buttonAction.has_value() || !scalarAction.has_value() || !rawButtonAction.has_value() || !rawVectorAction.has_value())
    {
        return;
    }

    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("state resynchronization processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();
    static_cast<void>(context.expectTrue(
        "empty profile processes the baseline frame",
        processor.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}).ok()));

    const Action::Types::Binding::ControlSelector buttonSelector =
        fixture.selector("key-a", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    const Action::Types::Binding::ControlSelector axisSelector =
        fixture.selector("axis", Input::Types::ControlKind::Axis, Input::Types::ValueKind::Float32);
    const Action::Types::Binding::ControlSelector vectorSelector =
        fixture.selector("vector-value", Input::Types::ControlKind::Unknown, Input::Types::ValueKind::Vector3F32);

    const auto buttonBinding = [&buttonSelector]
    {
        return Action::Types::Binding::Definition{
            .actionKey = "state.button",
            .source = Action::Types::Binding::Chord{.controls = {buttonSelector}, .gesture = Action::Types::Binding::Press{}},
        };
    };
    const auto scalarBinding = [&axisSelector]
    {
        return Action::Types::Binding::Definition{
            .actionKey = "state.scalar",
            .source = valueBinding(axisSelector),
        };
    };
    const auto rawButtonBinding = [&buttonSelector]
    {
        return Action::Types::Binding::Definition{
            .actionKey = "state.raw-button",
            .source = valueBinding(buttonSelector),
        };
    };
    const auto rawVectorBinding = [&vectorSelector]
    {
        return Action::Types::Binding::Definition{
            .actionKey = "state.raw-vector",
            .source = valueBinding(vectorSelector),
        };
    };

    using Action::Types::Binding::EditMode;
    static_cast<void>(context.expectTrue("button bind is accepted", processor.bind(buttonBinding(), EditMode::Replace).ok()));
    static_cast<void>(context.expectTrue("scalar bind is accepted", processor.bind(scalarBinding(), EditMode::Replace).ok()));
    static_cast<void>(context.expectTrue("raw Boolean bind is accepted", processor.bind(rawButtonBinding(), EditMode::Replace).ok()));
    static_cast<void>(context.expectTrue("raw vector bind is accepted", processor.bind(rawVectorBinding(), EditMode::Replace).ok()));

    if(!context.expectTrue("new bindings read current Input state", fixture.update(processor)))
    {
        return;
    }

    const Action::Types::ActionState *buttonState = processor.state(*buttonAction);
    const Action::Types::ActionState *scalarState = processor.state(*scalarAction);
    const Action::Types::ActionState *rawButtonState = processor.state(*rawButtonAction);
    const Action::Types::ActionState *rawVectorState = processor.state(*rawVectorAction);
    const bool *buttonValue = buttonState == nullptr ? nullptr : std::get_if<bool>(&buttonState->value);
    const float *scalarValue = scalarState == nullptr ? nullptr : std::get_if<float>(&scalarState->value);
    const bool *rawBooleanValue = rawButtonState == nullptr ? nullptr : std::get_if<bool>(&rawButtonState->value);
    const Input::Types::Vector3F32 *rawVectorValue =
        rawVectorState == nullptr ? nullptr : std::get_if<Input::Types::Vector3F32>(&rawVectorState->value);
    static_cast<void>(context.expectTrue(
        "held Boolean state is restored without a press trigger",
        buttonValue != nullptr && *buttonValue && buttonCallbacks.triggered == 0));
    static_cast<void>(context.expectTrue("absolute Scalar state is restored immediately", scalarValue != nullptr && *scalarValue == initialScalar));
    static_cast<void>(context.expectTrue("raw Boolean state is restored immediately", rawBooleanValue != nullptr && *rawBooleanValue));
    static_cast<void>(context.expectTrue("raw Vector3 state is restored immediately", rawVectorValue != nullptr && *rawVectorValue == vectorSample));

    static_cast<void>(fixture.source.invalidate(fixture.keyA));
    static_cast<void>(fixture.source.invalidate(fixture.axis));
    static_cast<void>(fixture.source.invalidate(fixture.vectorValue));
    if(!context.expectTrue("invalidated controls are processed", fixture.update(processor)))
    {
        return;
    }
    const Input::Types::ControlState *invalidatedButtonInputState =
        fixture.frame.findControlState(fixture.primaryDevice, {.hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x04}});
    static_cast<void>(context.expectTrue(
        "invalidated Input Boolean snapshot is unavailable",
        invalidatedButtonInputState != nullptr && invalidatedButtonInputState->validity != Input::Types::ValueValidity::Valid));
    buttonState = processor.state(*buttonAction);
    scalarState = processor.state(*scalarAction);
    rawButtonState = processor.state(*rawButtonAction);
    rawVectorState = processor.state(*rawVectorAction);
    static_cast<void>(context.expectTrue("invalidated Boolean state clears", buttonState != nullptr && !buttonState->active));
    scalarValue = scalarState == nullptr ? nullptr : std::get_if<float>(&scalarState->value);
    static_cast<void>(context.expectTrue("invalidated Scalar state returns to neutral", scalarValue != nullptr && *scalarValue == 0.0F));
    static_cast<void>(context.expectTrue(
        "invalidated raw Boolean becomes unavailable",
        rawButtonState != nullptr && std::holds_alternative<std::monostate>(rawButtonState->value)));
    static_cast<void>(context.expectTrue(
        "invalidated raw vector becomes unavailable",
        rawVectorState != nullptr && std::holds_alternative<std::monostate>(rawVectorState->value)));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.75F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.vectorValue, vectorSample));
    if(!context.expectTrue("same absolute values recover", fixture.update(processor)))
    {
        return;
    }
    scalarState = processor.state(*scalarAction);
    scalarValue = scalarState == nullptr ? nullptr : std::get_if<float>(&scalarState->value);
    static_cast<void>(
        context.expectTrue("absolute Scalar state recovers without further movement", scalarValue != nullptr && *scalarValue == initialScalar));

    buttonCallbacks.triggered = 0;
    static_cast<void>(context.expectTrue("held Boolean binding can be replaced", processor.bind(buttonBinding(), EditMode::Replace).ok()));
    static_cast<void>(context.expectTrue("absolute Scalar binding can be replaced", processor.bind(scalarBinding(), EditMode::Replace).ok()));
    static_cast<void>(context.expectTrue("raw Boolean binding can be replaced", processor.bind(rawButtonBinding(), EditMode::Replace).ok()));
    static_cast<void>(context.expectTrue("raw Vector3 binding can be replaced", processor.bind(rawVectorBinding(), EditMode::Replace).ok()));
    buttonState = processor.state(*buttonAction);
    scalarState = processor.state(*scalarAction);
    buttonValue = buttonState == nullptr ? nullptr : std::get_if<bool>(&buttonState->value);
    scalarValue = scalarState == nullptr ? nullptr : std::get_if<float>(&scalarState->value);
    static_cast<void>(context.expectTrue(
        "rebound Boolean state updates immediately without a synthetic trigger",
        buttonValue != nullptr && *buttonValue && buttonCallbacks.triggered == 0));
    static_cast<void>(context.expectTrue("rebound Scalar state updates immediately", scalarValue != nullptr && *scalarValue == initialScalar));
    if(!context.expectTrue("replaced bindings resynchronize from the current frame", fixture.update(processor)))
    {
        return;
    }
    buttonState = processor.state(*buttonAction);
    scalarState = processor.state(*scalarAction);
    buttonValue = buttonState == nullptr ? nullptr : std::get_if<bool>(&buttonState->value);
    scalarValue = scalarState == nullptr ? nullptr : std::get_if<float>(&scalarState->value);
    static_cast<void>(context.expectTrue(
        "rebound Boolean state is current without a synthetic trigger",
        buttonValue != nullptr && *buttonValue && buttonCallbacks.triggered == 0));
    static_cast<void>(context.expectTrue("rebound Scalar state is current", scalarValue != nullptr && *scalarValue == initialScalar));

    static_cast<void>(context.expectTrue("synthetic device disconnects", fixture.source.removeDevice(fixture.primaryDevice).ok()));
    static_cast<void>(context.expectTrue("disconnect clears bound state", fixture.update(processor)));

    const Input::Types::SyntheticDeviceDescription reconnectedDevice{
        .name = "Action Test Device Reconnected",
        .persistentKey = "action-test-device-reconnected",
        .elements =
            {{.name = "Axis",
              .persistentKey = "axis",
              .identity = {.hid = Input::Types::HidControlId{.usagePage = 0x01, .usage = 0x30}},
              .categories = Input::Types::ControlCategory::Axis,
              .kind = Input::Types::ValueKind::Float32}},
    };
    const auto reconnectedId = fixture.source.addDevice(reconnectedDevice);
    if(!context.expectTrue("replacement device connects", reconnectedId.ok()))
    {
        return;
    }
    const auto reconnectedAxis = fixture.source.findElement(reconnectedId.value(), "axis");
    if(!context.expectTrue("replacement axis resolves", reconnectedAxis.ok()))
    {
        return;
    }
    static_cast<void>(fixture.source.setAbsoluteValue(reconnectedAxis.value(), 0.75F));
    static_cast<void>(context.expectTrue("device reconnect restores the current absolute state", fixture.update(processor)));
    scalarState = processor.state(*scalarAction);
    scalarValue = scalarState == nullptr ? nullptr : std::get_if<float>(&scalarState->value);
    static_cast<void>(
        context.expectTrue("reconnected Scalar value is available without axis movement", scalarValue != nullptr && *scalarValue == 0.75F));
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
        .source =
            Action::Types::Binding::Value{
                .control = axis,
                .settings = scalarSettings,
            },
    });
    definition.bindings.push_back({
        .actionKey = "numeric.radial",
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
    if(!context.expectTrue("numeric limit actions and profile resolve", largeAction.has_value() && radialAction.has_value() && profileResult.ok()) ||
       !largeAction.has_value() || !radialAction.has_value())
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
