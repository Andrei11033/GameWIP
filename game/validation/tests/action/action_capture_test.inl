/// @file action_capture_test.inl
/// @brief Verifies release-completed chord capture and settled numeric capture.
void testBindingCapture(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    // Capture one key or a chord without asking the user to choose first.
    Action::Types::Binding::CaptureOptions buttonOptions{
        .controlKind = Input::Types::ControlKind::Button,
        .timeout = Action::Types::Seconds{2.0F},
        .maximumChordControls = 4,
    };
    auto buttonCaptureResult = Action::BindingCapture::create(fixture.frame, buttonOptions);
    if(!context.expectTrue("button capture starts", buttonCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture buttonCapture = std::move(buttonCaptureResult).value();

    auto buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{1.0F});
    static_cast<void>(context.expectTrue(
        "baseline-frame events are not replayed",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Waiting && buttonCapture.result() == nullptr));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.capture());

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.capture());
    buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "first press starts capture and waits for release",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Collecting && buttonCapture.result() == nullptr));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(fixture.capture());
    buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "a second held control joins the chord",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Collecting && buttonCapture.result() == nullptr));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.capture());
    buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "capture waits until every chord control is released",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.capture());
    buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    const Action::Types::Binding::Captured *buttonResult = buttonCapture.result();
    const auto *chord = buttonResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&buttonResult->source);
    static_cast<void>(context.expectTrue(
        "all releases complete the chord capture",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Captured && chord != nullptr &&
            chord->controls.size() == 2));
    static_cast<void>(context.expectTrue(
        "captured chord keeps press order",
        chord != nullptr && chord->controls[0].element.persistentKey == "key-a" && chord->controls[1].element.persistentKey == "key-b"));
    static_cast<void>(context.expectTrue(
        "weak device identity is reported instead of guessed",
        buttonResult != nullptr && buttonResult->status == Action::Types::Binding::Status::WeakIdentity));

    // A first active report can begin capture without a prior released-state report.
    auto firstPressCaptureResult = Action::BindingCapture::create(fixture.frame, buttonOptions);
    if(!context.expectTrue("first-press capture starts", firstPressCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture firstPressCapture = std::move(firstPressCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyD, true));
    static_cast<void>(fixture.capture());
    buttonState = firstPressCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "first observed button press starts capture",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyD, false));
    static_cast<void>(fixture.capture());
    buttonState = firstPressCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    const auto *firstPressResult = firstPressCapture.result();
    const auto *firstPressChord =
        firstPressResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&firstPressResult->source);
    static_cast<void>(context.expectTrue(
        "first-press capture completes after release",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Captured && firstPressChord != nullptr &&
            firstPressChord->controls.size() == 1));

    // A one-control capture uses the same flow as a chord capture.
    auto singleCaptureResult = Action::BindingCapture::create(fixture.frame, buttonOptions);
    if(!context.expectTrue("single-control capture starts", singleCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture singleCapture = std::move(singleCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, false));
    static_cast<void>(fixture.capture());
    buttonState = singleCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "unknown initial button value only establishes its baseline",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Waiting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, true));
    static_cast<void>(fixture.capture());
    buttonState = singleCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "single press is not saved while held",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Collecting && singleCapture.result() == nullptr));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, false));
    static_cast<void>(fixture.capture());
    buttonState = singleCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    const auto *singleResult = singleCapture.result();
    const auto *singleChord = singleResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&singleResult->source);
    static_cast<void>(context.expectTrue(
        "one press and release captures one control",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Captured && singleChord != nullptr &&
            singleChord->controls.size() == 1));

    // A held control that exceeds the capture timeout never becomes a binding.
    Action::Types::Binding::CaptureOptions timeoutOptions = buttonOptions;
    timeoutOptions.timeout = Action::Types::Seconds{0.1F};
    timeoutOptions.axisSettleTime = Action::Types::Seconds{0.05F};
    auto timeoutCaptureResult = Action::BindingCapture::create(fixture.frame, timeoutOptions);
    if(!context.expectTrue("timeout capture starts", timeoutCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture timeoutCapture = std::move(timeoutCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.capture());
    buttonState = timeoutCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.capture());
    buttonState = timeoutCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.1F});
    static_cast<void>(context.expectTrue(
        "held input times out without a partial result",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::TimedOut && timeoutCapture.result() == nullptr));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.capture());

    // Compare axis movement in descriptor-normalized units and finish at neutral.
    Action::Types::Binding::CaptureOptions axisOptions{
        .controlKind = Input::Types::ControlKind::Axis,
        .timeout = Action::Types::Seconds{2.0F},
        .axisSettleTime = Action::Types::Seconds{0.05F},
        .axisActivationThreshold = 0.25F,
        .axisReleaseThreshold = 0.10F,
    };
    auto axisCaptureResult = Action::BindingCapture::create(fixture.frame, axisOptions);
    if(!context.expectTrue("axis capture starts", axisCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture axisCapture = std::move(axisCaptureResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axisSecond, 0.0F));
    static_cast<void>(fixture.capture());
    auto axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "unknown initial axis values do not count as movement",
        axisState.ok() && axisState.value() == Action::Types::Binding::CaptureState::Waiting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 50.0F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axisSecond, 8.0F));
    static_cast<void>(fixture.capture());
    axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "axis movement starts capture and waits for neutral",
        axisState.ok() && axisState.value() == Action::Types::Binding::CaptureState::Collecting && axisCapture.result() == nullptr));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axisSecond, 0.0F));
    static_cast<void>(fixture.capture());
    axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    static_cast<void>(fixture.capture());
    static_cast<void>(axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F}));
    static_cast<void>(fixture.capture());
    axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    const Action::Types::Binding::Captured *axisResult = axisCapture.result();
    const auto *axis = axisResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&axisResult->source);
    static_cast<void>(context.expectTrue(
        "axis capture completes after returning to neutral",
        axisState.ok() && axisState.value() == Action::Types::Binding::CaptureState::Captured && axis != nullptr));
    static_cast<void>(context.expectTrue(
        "greatest normalized component movement wins",
        axis != nullptr && axis->control.element.persistentKey == "axis-second" && axis->component == 0 &&
            axis->reporting == Input::Types::ReportingMode::Absolute));

    // Relative controls finish after movement stops instead of waiting for a neutral value.
    auto relativeCaptureResult = Action::BindingCapture::create(fixture.frame, axisOptions);
    if(!context.expectTrue("relative value capture starts", relativeCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture relativeCapture = std::move(relativeCaptureResult).value();

    static_cast<void>(fixture.source.addRelativeDelta(fixture.relativeAxis, 0.25F));
    static_cast<void>(fixture.capture());
    auto relativeState = relativeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "relative movement starts capture",
        relativeState.ok() && relativeState.value() == Action::Types::Binding::CaptureState::Collecting && relativeCapture.result() == nullptr));

    static_cast<void>(fixture.capture());
    relativeState = relativeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.05F});
    const Action::Types::Binding::Captured *relativeResult = relativeCapture.result();
    const auto *relative = relativeResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&relativeResult->source);
    static_cast<void>(context.expectTrue(
        "relative capture completes after a quiet interval",
        relativeState.ok() && relativeState.value() == Action::Types::Binding::CaptureState::Captured && relative != nullptr &&
            relative->control.element.persistentKey == "relative-axis" && relative->reporting == Input::Types::ReportingMode::Relative));

    // Capture one aggregate control when Input exposes duplicate identities.
    {
        Input::System identitySystem;
        Input::Synthetic::Source identitySource;
        Input::Types::Configuration configuration{};
        configuration.enabledBackends.emplace();
        configuration.captureDeviceStates = false;

        if(!context.expectTrue("identity Input system opens", identitySystem.open(configuration).ok()) ||
           !context.expectTrue("identity synthetic source attaches", identitySource.attach(identitySystem).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription description{
            .name = "Identity Capture Device",
            .persistentKey = "identity-capture-device",
            .elements =
                {
                    {.name = "A",
                     .persistentKey = "identity-key-a",
                     .identity = {.standard = Input::Standard::Key::A},
                     .categories = Input::Types::ControlCategory::Key,
                     .kind = Input::Types::ValueKind::Boolean},
                    {.name = "A (alias 2)",
                     .persistentKey = "identity-key-a-second-source",
                     .identity = {.standard = Input::Standard::Key::A},
                     .categories = Input::Types::ControlCategory::Key,
                     .kind = Input::Types::ValueKind::Boolean},
                    {.name = "A (alias 3)",
                     .persistentKey = "identity-key-a-third-source",
                     .identity = {.standard = Input::Standard::Key::A},
                     .categories = Input::Types::ControlCategory::Key,
                     .kind = Input::Types::ValueKind::Boolean},
                },
        };
        const auto device = identitySource.addDevice(description);
        if(!context.expectTrue("identity test device registers", device.ok()))
        {
            return;
        }
        const auto element = identitySource.findElement(device.value(), "identity-key-a");
        const auto secondSourceElement = identitySource.findElement(device.value(), "identity-key-a-second-source");
        const auto thirdSourceElement = identitySource.findElement(device.value(), "identity-key-a-third-source");
        if(!context.expectTrue("identity test keys resolve", element.ok() && secondSourceElement.ok() && thirdSourceElement.ok()))
        {
            return;
        }

        Input::Types::Frame identityFrame;
        if(!context.expectTrue("identity capture baseline succeeds", identitySystem.capture(identityFrame).ok()))
        {
            return;
        }
        const auto identityDevices = identitySystem.devices();
        if(!context.expectTrue("identity descriptors are available", identityDevices.ok()))
        {
            return;
        }
        auto identityCaptureResult = Action::BindingCapture::create(identityFrame, buttonOptions);
        if(!context.expectTrue("identity capture starts", identityCaptureResult.ok()))
        {
            return;
        }
        Action::BindingCapture identityCapture = std::move(identityCaptureResult).value();

        static_cast<void>(identitySource.setAbsoluteValue(element.value(), true));
        static_cast<void>(identitySource.setAbsoluteValue(secondSourceElement.value(), true));
        static_cast<void>(identitySource.setAbsoluteValue(thirdSourceElement.value(), true));
        static_cast<void>(identitySystem.capture(identityFrame));
        auto identityCaptureState = identityCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});

        static_cast<void>(identitySource.setAbsoluteValue(element.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        identityCaptureState = identityCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});
        static_cast<void>(context.expectTrue(
            "capture waits while the aggregate control remains active after the first release",
            identityCaptureState.ok() && identityCaptureState.value() == Action::Types::Binding::CaptureState::Collecting));

        static_cast<void>(identitySource.setAbsoluteValue(secondSourceElement.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        identityCaptureState = identityCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});
        static_cast<void>(context.expectTrue(
            "capture waits while the aggregate control remains active after the second release",
            identityCaptureState.ok() && identityCaptureState.value() == Action::Types::Binding::CaptureState::Collecting));

        static_cast<void>(identitySource.setAbsoluteValue(thirdSourceElement.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        identityCaptureState = identityCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});
        const Action::Types::Binding::Captured *identityResult = identityCapture.result();
        const auto *identityChord = identityResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&identityResult->source);
        static_cast<void>(context.expectTrue(
            "aggregate release captures one control and retains its exact and standard identity",
            identityCaptureState.ok() && identityCaptureState.value() == Action::Types::Binding::CaptureState::Captured && identityChord != nullptr &&
                identityChord->controls.size() == 1 && identityChord->controls.front().element.persistentKey == "identity-key-a" &&
                identityChord->controls.front().element.standard == Input::Standard::Key::A));

        static_cast<void>(identitySource.detach());
        static_cast<void>(identitySystem.close());
    }
}
