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
}
