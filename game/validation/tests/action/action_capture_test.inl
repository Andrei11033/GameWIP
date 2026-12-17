/// @file action_capture_test.inl
/// @brief Verifies chord capture and persistent identity reporting.
void testBindingCapture(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    Action::Types::Binding::CaptureOptions options{
        .controlKind = Input::Types::ControlKind::Button,
        .timeout = Action::Types::Seconds{2.0F},
        .chordWindow = Action::Types::Seconds{0.1F},
        .maximumChordControls = 4,
        .captureChord = true,
    };
    auto captureResult = Action::BindingCapture::create(options);
    if(!context.expectTrue("binding capture starts", captureResult.ok()))
    {
        return;
    }
    Action::BindingCapture capture = std::move(captureResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.capture());

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.capture());
    auto state = capture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "first generic control starts chord capture",
        state.ok() && state.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(fixture.capture());
    state = capture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "second control joins the unordered chord",
        state.ok() && state.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(fixture.capture());
    state = capture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.1F});
    static_cast<void>(context.expectTrue(
        "chord capture completes after its window",
        state.ok() && state.value() == Action::Types::Binding::CaptureState::Captured));

    const Action::Types::Binding::Captured *result = capture.result();
    static_cast<void>(context.expectTrue("captured binding owns both selectors", result != nullptr && result->controls.size() == 2));
    static_cast<void>(context.expectTrue(
        "weak device identity is reported instead of guessed",
        result != nullptr && result->status == Action::Types::Binding::Status::WeakIdentity));
    static_cast<void>(context.expectTrue(
        "captured controls can be stored in a profile",
        result != nullptr && result->controls[0].device.singleDevice && result->controls[0].element.persistentKey.has_value()));

    Action::Types::Binding::CaptureOptions axisOptions{
        .controlKind = Input::Types::ControlKind::Axis,
        .timeout = Action::Types::Seconds{1.0F},
        .captureChord = false,
    };
    auto axisCaptureResult = Action::BindingCapture::create(axisOptions);
    if(!context.expectTrue("axis binding capture starts", axisCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture axisCapture = std::move(axisCaptureResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.capture());
    auto axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "axis baseline does not capture an unknown initial value",
        axisState.ok() && axisState.value() == Action::Types::Binding::CaptureState::Waiting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.75F));
    static_cast<void>(fixture.capture());
    axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    const Action::Types::Binding::Captured *axisResult = axisCapture.result();
    static_cast<void>(context.expectTrue(
        "absolute axis movement captures its control",
        axisState.ok() && axisState.value() == Action::Types::Binding::CaptureState::Captured && axisResult != nullptr &&
            axisResult->controls.size() == 1 && axisResult->controls[0].element.controlKind == Input::Types::ControlKind::Axis));

    Action::Types::Binding::CaptureOptions buttonOptions{
        .controlKind = Input::Types::ControlKind::Button,
        .timeout = Action::Types::Seconds{1.0F},
        .captureChord = false,
    };
    auto buttonCaptureResult = Action::BindingCapture::create(buttonOptions);
    if(!context.expectTrue("button binding capture starts", buttonCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture buttonCapture = std::move(buttonCaptureResult).value();

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, true));
    static_cast<void>(fixture.capture());
    auto buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "unknown absolute button baseline does not capture as a press",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Waiting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, false));
    static_cast<void>(fixture.capture());
    buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "button release only establishes its baseline",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Waiting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyC, true));
    static_cast<void>(fixture.capture());
    buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "known absolute button press is captured",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Captured));

    auto relativeCaptureResult = Action::BindingCapture::create(axisOptions);
    if(!context.expectTrue("relative axis binding capture starts", relativeCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture relativeCapture = std::move(relativeCaptureResult).value();

    static_cast<void>(fixture.source.addRelativeDelta(fixture.relativeAxis, 0.25F));
    static_cast<void>(fixture.capture());
    const auto relativeState = relativeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "relative axis delta is captured without an absolute baseline",
        relativeState.ok() && relativeState.value() == Action::Types::Binding::CaptureState::Captured && relativeCapture.result() != nullptr &&
            relativeCapture.result()->controls.size() == 1));
}
