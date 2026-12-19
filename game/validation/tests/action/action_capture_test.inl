/// @file action_capture_test.inl
/// @brief Verifies release-completed chord capture and movement-ranked numeric capture.
void testBindingCapture(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    // Explicit capture modes ignore input outside the selected source class.
    Action::Types::Binding::CaptureOptions chordModeOptions{
        .mode = Action::Types::Binding::CaptureMode::Chord,
        .timeout = Action::Types::Seconds{2.0F},
    };
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.capture());
    auto chordModeResult = Action::BindingCapture::create(fixture.frame, chordModeOptions);
    if(!context.expectTrue("chord-only capture starts", chordModeResult.ok()))
    {
        return;
    }
    Action::BindingCapture chordModeCapture = std::move(chordModeResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 50.0F));
    static_cast<void>(fixture.capture());
    auto chordModeState = chordModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "chord-only capture ignores numeric movement",
        chordModeState.ok() && chordModeState.value() == Action::Types::Binding::CaptureState::Waiting));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.capture());
    static_cast<void>(chordModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.capture());
    chordModeState = chordModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.capture());
    chordModeState = chordModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "chord-only capture still accepts discrete controls",
        chordModeState.ok() && chordModeState.value() == Action::Types::Binding::CaptureState::Captured));

    Action::Types::Binding::CaptureOptions numericModeOptions{
        .mode = Action::Types::Binding::CaptureMode::Numeric,
        .timeout = Action::Types::Seconds{2.0F},
        .axisSelectionWindow = Action::Types::Seconds{0.05F},
    };
    auto numericModeResult = Action::BindingCapture::create(fixture.frame, numericModeOptions);
    if(!context.expectTrue("numeric-only capture starts", numericModeResult.ok()))
    {
        return;
    }
    Action::BindingCapture numericModeCapture = std::move(numericModeResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(fixture.capture());
    auto numericModeState = numericModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "numeric-only capture ignores button presses",
        numericModeState.ok() && numericModeState.value() == Action::Types::Binding::CaptureState::Waiting));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.capture());
    static_cast<void>(numericModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F}));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 50.0F));
    static_cast<void>(fixture.capture());
    numericModeState = numericModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.capture());
    numericModeState = numericModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.capture());
    numericModeState = numericModeCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.05F});
    static_cast<void>(context.expectTrue(
        "numeric-only capture accepts axis movement",
        numericModeState.ok() && numericModeState.value() == Action::Types::Binding::CaptureState::Captured));

    Action::Types::Binding::CaptureOptions absoluteAxisOptions{
        .mode = Action::Types::Binding::CaptureMode::Numeric,
        .reporting = Input::Types::ReportingMode::Absolute,
        .timeout = Action::Types::Seconds{2.0F},
        .axisSelectionWindow = Action::Types::Seconds{0.05F},
    };
    auto absoluteAxisResult = Action::BindingCapture::create(fixture.frame, absoluteAxisOptions);
    if(!context.expectTrue("absolute-axis-only capture starts", absoluteAxisResult.ok()))
    {
        return;
    }
    Action::BindingCapture absoluteAxisCapture = std::move(absoluteAxisResult).value();
    static_cast<void>(fixture.source.addRelativeDelta(fixture.relativeAxis, 0.25F));
    static_cast<void>(fixture.capture());
    auto absoluteAxisState = absoluteAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "absolute-axis-only capture ignores relative movement",
        absoluteAxisState.ok() && absoluteAxisState.value() == Action::Types::Binding::CaptureState::Waiting));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 50.0F));
    static_cast<void>(fixture.capture());
    absoluteAxisState = absoluteAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.capture());
    absoluteAxisState = absoluteAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.capture());
    absoluteAxisState = absoluteAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.05F});
    const Action::Types::Binding::Captured *absoluteAxis = absoluteAxisCapture.result();
    const auto *absoluteAxisValue = absoluteAxis == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&absoluteAxis->source);
    static_cast<void>(context.expectTrue(
        "absolute-axis-only capture accepts an absolute control",
        absoluteAxisState.ok() && absoluteAxisState.value() == Action::Types::Binding::CaptureState::Captured && absoluteAxisValue != nullptr &&
            absoluteAxisValue->reporting == Input::Types::ReportingMode::Absolute));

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

    const std::array expectedA{
        Action::Types::Binding::ControlSelector::matching(
            {.persistentKey = std::string{"action-test-device"}},
            {
                .hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x04},
                .controlKind = Input::Types::ControlKind::Button,
                .valueKind = Input::Types::ValueKind::Boolean,
            }),
    };
    const std::array expectedChord{
        expectedA[0],
        fixture.selector("key-b", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean),
    };
    static_cast<void>(context.expectTrue("capture reports a matching partial chord", buttonCapture.isChordComplete(expectedA)));
    static_cast<void>(context.expectFalse("capture reports a missing chord member", buttonCapture.isChordComplete(expectedChord)));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(fixture.capture());
    buttonState = buttonCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "a second held control joins the chord",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Collecting && buttonCapture.result() == nullptr));
    static_cast<void>(context.expectTrue("capture reports all expected chord controls before release", buttonCapture.isChordComplete(expectedChord)));
    const std::array overlappingSelectors{
        Action::Types::Binding::ControlSelector::matching({}, {.controlKind = Input::Types::ControlKind::Button}),
        expectedA[0],
    };
    static_cast<void>(
        context.expectTrue("overlapping selectors can match distinct captured controls", buttonCapture.isChordComplete(overlappingSelectors)));
    const std::array duplicateExpected{expectedA[0], expectedA[0]};
    static_cast<void>(
        context.expectFalse("one captured control cannot satisfy duplicate chord selectors", buttonCapture.isChordComplete(duplicateExpected)));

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
    static_cast<void>(context.expectTrue("completed chord still matches its expected selectors", buttonCapture.isChordComplete(expectedChord)));
    const auto firstChordHid = chord != nullptr && chord->controls.size() == 2 ? chord->controls[0].element.hid : std::nullopt;
    static_cast<void>(context.expectTrue(
        "captured chord keeps press order",
        chord != nullptr && chord->controls.size() == 2 && firstChordHid.has_value() && firstChordHid->usagePage == 0x07 &&
            firstChordHid->usage == 0x04 && chord->controls[1].element.persistentKey == "key-b"));
    static_cast<void>(context.expectTrue(
        "weak device identity is reported instead of guessed",
        buttonResult != nullptr && buttonResult->status == Action::Types::Binding::Status::WeakIdentity));

    auto cancelledCaptureResult = Action::BindingCapture::create(fixture.frame, buttonOptions);
    if(!context.expectTrue("cancellable capture starts", cancelledCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture cancelledCapture = std::move(cancelledCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.capture());
    buttonState = cancelledCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "live chord matches before cancellation",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Collecting && cancelledCapture.isChordComplete(expectedA)));
    cancelledCapture.cancel();
    static_cast<void>(context.expectFalse("cancelled chord is no longer reported complete", cancelledCapture.isChordComplete(expectedA)));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.capture());

    auto recoveryCaptureResult = Action::BindingCapture::create(fixture.frame, buttonOptions);
    if(!context.expectTrue("capture recovery starts", recoveryCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture recoveryCapture = std::move(recoveryCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.capture());
    buttonState = recoveryCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.source.markDiscontinuity());
    static_cast<void>(fixture.capture());
    buttonState = recoveryCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "an incomplete frame clears the partial chord and waits for Input recovery",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Resynchronizing && recoveryCapture.result() == nullptr));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(fixture.capture());
    buttonState = recoveryCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.capture());
    buttonState = recoveryCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    const auto *recoveredResult = recoveryCapture.result();
    const auto *recoveredChord = recoveredResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&recoveredResult->source);
    static_cast<void>(context.expectTrue(
        "capture resumes from fresh input after the incomplete frame",
        buttonState.ok() && buttonState.value() == Action::Types::Binding::CaptureState::Captured && recoveredChord != nullptr &&
            recoveredChord->controls.size() == 1 && recoveredChord->controls[0].element.persistentKey == "key-b"));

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
    timeoutOptions.axisSelectionWindow = Action::Types::Seconds{0.05F};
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

    // Compare axis movement in descriptor-normalized units during a fixed selection window.
    Action::Types::Binding::CaptureOptions axisOptions{
        .controlKind = Input::Types::ControlKind::Axis,
        .timeout = Action::Types::Seconds{2.0F},
        .axisSelectionWindow = Action::Types::Seconds{0.05F},
        .axisActivationThreshold = 0.25F,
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
        "axis movement starts capture and opens the selection window",
        axisState.ok() && axisState.value() == Action::Types::Binding::CaptureState::Collecting && axisCapture.result() == nullptr));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axisSecond, 0.0F));
    static_cast<void>(fixture.capture());
    axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    static_cast<void>(fixture.capture());
    static_cast<void>(axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F}));
    static_cast<void>(fixture.capture());
    axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    static_cast<void>(fixture.capture());
    axisState = axisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    const Action::Types::Binding::Captured *axisResult = axisCapture.result();
    const auto *axis = axisResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&axisResult->source);
    static_cast<void>(context.expectTrue(
        "axis capture completes after the selection window",
        axisState.ok() && axisState.value() == Action::Types::Binding::CaptureState::Captured && axis != nullptr));
    static_cast<void>(context.expectTrue(
        "greatest normalized component movement wins",
        axis != nullptr && axis->control.element.persistentKey == "axis-second" && axis->component == 0 &&
            axis->reporting == Input::Types::ReportingMode::Absolute));

    // A calibrated endpoint confirms the candidate before the comparison window expires.
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 0.0F));
    static_cast<void>(fixture.capture());
    Action::Types::Binding::CaptureOptions limitOptions = axisOptions;
    limitOptions.axisSelectionWindow = Action::Types::Seconds{1.0F};
    auto limitCaptureResult = Action::BindingCapture::create(fixture.frame, limitOptions);
    if(!context.expectTrue("axis limit capture starts", limitCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture limitCapture = std::move(limitCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 100.0F));
    static_cast<void>(fixture.capture());
    const auto limitState = limitCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    const Action::Types::Binding::Captured *limitResult = limitCapture.result();
    const auto *limitAxis = limitResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&limitResult->source);
    static_cast<void>(context.expectTrue(
        "reaching a known axis limit completes capture immediately",
        limitState.ok() && limitState.value() == Action::Types::Binding::CaptureState::Captured && limitAxis != nullptr &&
            limitAxis->control.element.hid.has_value() && limitAxis->control.element.hid->usagePage == 0x01 &&
            limitAxis->control.element.hid->usage == 0x30));

    // Continued absolute movement does not extend the selection window.
    Action::Types::Binding::CaptureOptions heldAxisOptions = axisOptions;
    heldAxisOptions.axisSelectionWindow = Action::Types::Seconds{0.2F};
    auto heldAxisCaptureResult = Action::BindingCapture::create(fixture.frame, heldAxisOptions);
    if(!context.expectTrue("non-centering axis capture starts", heldAxisCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture heldAxisCapture = std::move(heldAxisCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 50.0F));
    static_cast<void>(fixture.capture());
    auto heldAxisState = heldAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "non-centering axis movement starts capture",
        heldAxisState.ok() && heldAxisState.value() == Action::Types::Binding::CaptureState::Collecting));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 50.5F));
    static_cast<void>(fixture.capture());
    heldAxisState = heldAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    for(std::size_t tick = 0; tick < 7; ++tick)
    {
        static_cast<void>(fixture.capture());
        heldAxisState = heldAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    }
    static_cast<void>(context.expectTrue(
        "absolute movement remains eligible while candidates are compared",
        heldAxisState.ok() && heldAxisState.value() == Action::Types::Binding::CaptureState::Collecting));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 60.0F));
    static_cast<void>(fixture.capture());
    heldAxisState = heldAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    static_cast<void>(context.expectTrue(
        "capture remains open before the selection window ends",
        heldAxisState.ok() && heldAxisState.value() == Action::Types::Binding::CaptureState::Collecting));
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.axis, 70.0F));
    static_cast<void>(fixture.capture());
    heldAxisState = heldAxisCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.02F});
    const Action::Types::Binding::Captured *heldAxisResult = heldAxisCapture.result();
    const auto *heldAxis = heldAxisResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&heldAxisResult->source);
    static_cast<void>(context.expectTrue(
        "absolute capture completes while the value is still changing",
        heldAxisState.ok() && heldAxisState.value() == Action::Types::Binding::CaptureState::Captured && heldAxis != nullptr &&
            heldAxis->control.element.hid.has_value() && heldAxis->control.element.hid->usagePage == 0x01 &&
            heldAxis->control.element.hid->usage == 0x30));

    // Relative controls rank accumulated movement during the same fixed window.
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
        "relative capture completes after its selection window",
        relativeState.ok() && relativeState.value() == Action::Types::Binding::CaptureState::Captured && relative != nullptr &&
            relative->control.element.persistentKey == "relative-axis" && relative->reporting == Input::Types::ReportingMode::Relative));

    auto vectorWheelCaptureResult = Action::BindingCapture::create(fixture.frame, axisOptions);
    if(!context.expectTrue("Vector2 wheel capture starts", vectorWheelCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture vectorWheelCapture = std::move(vectorWheelCaptureResult).value();
    static_cast<void>(fixture.source.addRelativeDelta(fixture.vector2Axis, Input::Types::Vector2F32{3.0F, -8.0F}));
    static_cast<void>(fixture.capture());
    auto vectorWheelState = vectorWheelCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.capture());
    vectorWheelState = vectorWheelCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.05F});
    const Action::Types::Binding::Captured *vectorWheelResult = vectorWheelCapture.result();
    const auto *vectorWheel = vectorWheelResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&vectorWheelResult->source);
    static_cast<void>(context.expectTrue(
        "relative Vector2 wheel compares both components and captures the larger movement",
        vectorWheelState.ok() && vectorWheelState.value() == Action::Types::Binding::CaptureState::Captured && vectorWheel != nullptr &&
            vectorWheel->control.element.persistentKey == "vector2-axis" && vectorWheel->component == 1 &&
            vectorWheel->reporting == Input::Types::ReportingMode::Relative));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.vectorValue, Input::Types::Vector3F32{0.0F, 0.0F, 0.0F}));
    static_cast<void>(fixture.capture());
    Action::Types::Binding::CaptureOptions sensorOptions{};
    sensorOptions.mode = Action::Types::Binding::CaptureMode::Numeric;
    sensorOptions.axisSelectionWindow = Action::Types::Seconds{0.05F};
    auto sensorCaptureResult = Action::BindingCapture::create(fixture.frame, sensorOptions);
    if(!context.expectTrue("sensor capture starts when no categories are excluded", sensorCaptureResult.ok()))
    {
        return;
    }
    Action::BindingCapture sensorCapture = std::move(sensorCaptureResult).value();
    static_cast<void>(fixture.source.setAbsoluteValue(fixture.vectorValue, Input::Types::Vector3F32{0.1F, 0.2F, 0.8F}));
    static_cast<void>(fixture.capture());
    auto sensorState = sensorCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(fixture.capture());
    sensorState = sensorCapture.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.05F});
    const Action::Types::Binding::Captured *sensorResult = sensorCapture.result();
    const auto *sensor = sensorResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedValue>(&sensorResult->source);
    static_cast<void>(context.expectTrue(
        "general Numeric capture recognizes movement on an included sensor",
        sensorState.ok() && sensorState.value() == Action::Types::Binding::CaptureState::Captured && sensor != nullptr));
    static_cast<void>(context.expectTrue(
        "general Numeric capture binds the included sensor control",
        sensor != nullptr && sensor->control.element.hid.has_value() && sensor->control.element.hid->usagePage == 0x20 &&
            sensor->control.element.hid->usage == 0x73));
    static_cast<void>(context.expectTrue("Numeric capture selects the sensor's strongest component", sensor != nullptr && sensor->component == 2));

    // Capture one aggregate control when Input exposes duplicate identities.
    {
        Input::System identitySystem;
        Input::Synthetic::Source identitySource;
        Input::Types::Configuration configuration{};
        configuration.enabledBackends.emplace();
        configuration.captureDeviceStates = false;
        configuration.captureControlStates = true;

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
        const Input::Types::SyntheticDeviceDescription secondDescription{
            .name = "Second Identity Capture Device",
            .persistentKey = "identity-capture-device-two",
            .elements =
                {{.name = "A",
                  .persistentKey = "identity-key-a-second-device",
                  .identity = {.standard = Input::Standard::Key::A},
                  .categories = Input::Types::ControlCategory::Key,
                  .kind = Input::Types::ValueKind::Boolean}},
        };
        const auto device = identitySource.addDevice(description);
        const auto secondDevice = identitySource.addDevice(secondDescription);
        if(!context.expectTrue("both identity test devices register", device.ok() && secondDevice.ok()))
        {
            return;
        }
        const auto element = identitySource.findElement(device.value(), "identity-key-a");
        const auto secondSourceElement = identitySource.findElement(device.value(), "identity-key-a-second-source");
        const auto thirdSourceElement = identitySource.findElement(device.value(), "identity-key-a-third-source");
        const auto secondDeviceElement = identitySource.findElement(secondDevice.value(), "identity-key-a-second-device");
        if(!context.expectTrue(
               "identity test keys resolve",
               element.ok() && secondSourceElement.ok() && thirdSourceElement.ok() && secondDeviceElement.ok()))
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
        static_cast<void>(identitySource.setAbsoluteValue(secondDeviceElement.value(), true));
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
        static_cast<void>(context.expectTrue(
            "capture waits for the same standard control on another device",
            identityCaptureState.ok() && identityCaptureState.value() == Action::Types::Binding::CaptureState::Collecting));

        static_cast<void>(identitySource.setAbsoluteValue(secondDeviceElement.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        identityCaptureState = identityCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});
        const Action::Types::Binding::Captured *identityResult = identityCapture.result();
        const auto *identityChord = identityResult == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&identityResult->source);
        static_cast<void>(context.expectTrue(
            "global capture stores one semantic control without a device path",
            identityCaptureState.ok() && identityCaptureState.value() == Action::Types::Binding::CaptureState::Captured && identityChord != nullptr &&
                identityChord->controls.size() == 1 && identityChord->controls.front().device.persistentKey == std::nullopt &&
                identityChord->controls.front().element.persistentKey == std::nullopt &&
                identityChord->controls.front().element.standard == Input::Standard::Key::A));

        // A device filter scopes both which input is captured and the saved binding.
        Action::Types::Binding::CaptureOptions deviceCaptureOptions = buttonOptions;
        deviceCaptureOptions.device.persistentKey = "identity-capture-device";
        auto deviceCaptureResult = Action::BindingCapture::create(identityFrame, deviceCaptureOptions);
        if(!context.expectTrue("device-scoped capture starts", deviceCaptureResult.ok()))
        {
            return;
        }
        Action::BindingCapture deviceCapture = std::move(deviceCaptureResult).value();

        static_cast<void>(identitySource.setAbsoluteValue(secondDeviceElement.value(), true));
        static_cast<void>(identitySystem.capture(identityFrame));
        auto deviceCaptureState = deviceCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});
        static_cast<void>(context.expectTrue(
            "capture filter ignores another device",
            deviceCaptureState.ok() && deviceCaptureState.value() == Action::Types::Binding::CaptureState::Waiting));
        static_cast<void>(identitySource.setAbsoluteValue(secondDeviceElement.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        deviceCaptureState = deviceCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});

        static_cast<void>(identitySource.setAbsoluteValue(element.value(), true));
        static_cast<void>(identitySystem.capture(identityFrame));
        deviceCaptureState = deviceCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});
        static_cast<void>(identitySource.setAbsoluteValue(element.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        deviceCaptureState = deviceCapture.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F});
        const auto *deviceCaptured = deviceCapture.result();
        const auto *deviceChord = deviceCaptured == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&deviceCaptured->source);
        static_cast<void>(context.expectTrue(
            "device-scoped capture retains the selected device identity",
            deviceCaptureState.ok() && deviceCaptureState.value() == Action::Types::Binding::CaptureState::Captured && deviceChord != nullptr &&
                deviceChord->controls.size() == 1 && deviceChord->controls.front().device.persistentKey == "identity-capture-device" &&
                deviceChord->controls.front().element.standard == Input::Standard::Key::A));

        // A standard selector resolves once per logical device and ignores duplicate source descriptors.
        Action::MapDefinition standardDefinition = baseDefinition({{.key = "standard.key", .kind = Action::Types::ActionKind::Button}});
        standardDefinition.bindings.push_back({
            .actionKey = "standard.key",
            .source = Action::Types::Binding::Chord{.controls = {Action::Standard::Key::A}, .gesture = Action::Types::Binding::Press{}},
        });
        auto standardMapResult = Action::Map::create(std::move(standardDefinition));
        if(!context.expectTrue("standard binding map creates", standardMapResult.ok()))
        {
            return;
        }
        Action::Map standardMap = std::move(standardMapResult).value();
        const auto standardAction = standardMap.findAction("standard.key");
        auto standardProfileResult = standardMap.makeDefaultProfile();
        if(!context.expectTrue("standard binding profile creates", standardAction.has_value() && standardProfileResult.ok()))
        {
            return;
        }
        auto standardProcessorResult = Action::Processor::create(standardMap, std::move(standardProfileResult).value());
        if(!context.expectTrue("standard binding processor creates", standardProcessorResult.ok()))
        {
            return;
        }
        Action::Processor standardProcessor = std::move(standardProcessorResult).value();
        static_cast<void>(standardProcessor.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F}));
        static_cast<void>(context.expectEq(
            "standard binding resolves across device descriptors",
            Action::Types::Binding::Status::Ready,
            standardProcessor.bindingStatus({1})));

        static_cast<void>(identitySource.setAbsoluteValue(element.value(), true));
        static_cast<void>(identitySource.setAbsoluteValue(secondSourceElement.value(), true));
        static_cast<void>(identitySource.setAbsoluteValue(thirdSourceElement.value(), true));
        static_cast<void>(identitySystem.capture(identityFrame));
        static_cast<void>(standardProcessor.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F}));
        static_cast<void>(context.expectTrue(
            "standard action activates from the first device",
            standardAction.has_value() && standardProcessor.state(*standardAction) != nullptr && standardProcessor.state(*standardAction)->active));

        static_cast<void>(identitySource.setAbsoluteValue(secondDeviceElement.value(), true));
        static_cast<void>(identitySystem.capture(identityFrame));
        static_cast<void>(standardProcessor.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F}));
        static_cast<void>(context.expectTrue("standard A is active in the aggregate frame query", identityFrame.isDown(Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue(
            "first device reports its standard control while both are held",
            identityFrame.isDown(device.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue(
            "second device reports its standard control while both are held",
            identityFrame.isDown(secondDevice.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue(
            "standard action stays active while both devices hold the control",
            standardAction.has_value() && standardProcessor.state(*standardAction) != nullptr && standardProcessor.state(*standardAction)->active));
        static_cast<void>(identitySource.setAbsoluteValue(element.value(), false));
        static_cast<void>(identitySource.setAbsoluteValue(secondSourceElement.value(), false));
        static_cast<void>(identitySource.setAbsoluteValue(thirdSourceElement.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        static_cast<void>(standardProcessor.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F}));
        static_cast<void>(context.expectTrue(
            "standard action remains active while another device holds the control",
            standardAction.has_value() && standardProcessor.state(*standardAction) != nullptr && standardProcessor.state(*standardAction)->active));

        static_cast<void>(identitySource.setAbsoluteValue(secondDeviceElement.value(), false));
        static_cast<void>(identitySystem.capture(identityFrame));
        static_cast<void>(standardProcessor.update(identityFrame, identityDevices.value(), Action::Types::Seconds{0.016F}));
        static_cast<void>(context.expectTrue(
            "standard action deactivates after every device releases",
            standardAction.has_value() && standardProcessor.state(*standardAction) != nullptr && !standardProcessor.state(*standardAction)->active));

        static_cast<void>(identitySource.detach());
        static_cast<void>(identitySystem.close());
    }
}

/// @brief Verifies capture-session context ownership and profile editing.
void testBindingSession(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    const Action::Types::Binding::ControlSelector originalControl =
        fixture.selector("key-b", Input::Types::ControlKind::Button, Input::Types::ValueKind::Boolean);
    Action::MapDefinition definition{
        .contexts =
            {
                {.key = "gameplay", .label = "Gameplay", .activeByDefault = true},
                {.key = "capture", .label = "Capture", .priority = 100, .mode = Action::Types::ContextMode::Exclusive, .bindingCapture = true},
            },
        .actions =
            {
                {.key = "test.action", .kind = Action::Types::ActionKind::Button, .contexts = {"gameplay"}},
                {.key = "capture.cancel", .kind = Action::Types::ActionKind::Button, .contexts = {"capture"}},
            },
        .bindings =
            {
                {
                    .actionKey = "test.action",
                    .source =
                        Action::Types::Binding::Chord{
                            .controls = {originalControl},
                            .gesture = Action::Types::Binding::Press{},
                        },
                },
            },
    };

    auto mapResult = Action::Map::create(std::move(definition));
    if(!context.expectTrue("binding-session map is valid", mapResult.ok()))
    {
        return;
    }
    Action::Map map = std::move(mapResult).value();
    auto profileResult = map.makeDefaultProfile();
    if(!context.expectTrue("binding-session profile is created", profileResult.ok()))
    {
        return;
    }
    auto processorResult = Action::Processor::create(map, std::move(profileResult).value());
    if(!context.expectTrue("binding-session processor is created", processorResult.ok()))
    {
        return;
    }
    Action::Processor processor = std::move(processorResult).value();
    const Action::Types::Binding::Id originalBinding = processor.profile().bindings().front().id;

    Action::Types::Binding::CaptureOptions options{
        .controlKind = Input::Types::ControlKind::Button,
        .timeout = Action::Types::Seconds{2.0F},
    };
    auto sessionResult = Action::BindingSession::createCaptureOnly(processor, fixture.frame, "test.action", options);
    if(!context.expectTrue("capture-only binding session starts", sessionResult.ok()))
    {
        return;
    }
    Action::BindingSession session = std::move(sessionResult).value();
    static_cast<void>(context.expectEq(
        "capture session pauses gameplay bindings",
        Action::Types::Binding::Status::ContextInactive,
        processor.bindingStatus(originalBinding)));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, true));
    static_cast<void>(fixture.capture());
    auto captureState = session.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "binding session waits for the first captured control to release",
        captureState.ok() && captureState.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, true));
    static_cast<void>(fixture.capture());
    captureState = session.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "binding session captures a second chord control",
        captureState.ok() && captureState.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyA, false));
    static_cast<void>(fixture.capture());
    captureState = session.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "binding session waits until every captured control is released",
        captureState.ok() && captureState.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(fixture.source.setAbsoluteValue(fixture.keyB, false));
    static_cast<void>(fixture.capture());
    captureState = session.update(fixture.frame, fixture.devices(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "binding session retains its completed chord for review",
        captureState.ok() && captureState.value() == Action::Types::Binding::CaptureState::Captured && session.captured() != nullptr));

    const auto *capturedChord =
        session.captured() == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&session.captured()->source);
    const auto capturedFirstHid =
        capturedChord != nullptr && capturedChord->controls.size() == 2 ? capturedChord->controls[0].element.hid : std::nullopt;
    static_cast<void>(context.expectTrue(
        "captured chord keeps the controls in press order",
        capturedChord != nullptr && capturedChord->controls.size() == 2 && capturedFirstHid.has_value() && capturedFirstHid->usagePage == 0x07 &&
            capturedFirstHid->usage == 0x04 && capturedChord->controls[1].element.persistentKey == "key-b"));

    const auto edit = session.bindCaptured(
        Action::Types::Binding::Chord{
            .gesture = Action::Types::Binding::Press{},
            .orderPolicy = Action::Types::Binding::ChordOrderPolicy::ListedOrder,
        },
        Action::Types::Binding::EditMode::Replace);
    const bool reboundFrameProcessed = edit.ok() && fixture.update(processor);
    static_cast<void>(
        context.expectTrue("binding session replaces the action binding", reboundFrameProcessed && processor.profile().bindings().size() == 1));
    const auto *storedChord = processor.profile().bindings().empty()
                                  ? nullptr
                                  : std::get_if<Action::Types::Binding::Chord>(&processor.profile().bindings().front().definition.source);
    const auto storedFirstHid = storedChord != nullptr && storedChord->controls.size() == 2 ? storedChord->controls[0].element.hid : std::nullopt;
    static_cast<void>(context.expectTrue(
        "captured press order is retained by an opted-in ordered binding",
        storedChord != nullptr && storedChord->orderPolicy == Action::Types::Binding::ChordOrderPolicy::ListedOrder &&
            storedChord->controls.size() == 2 && storedFirstHid.has_value() && storedFirstHid->usagePage == 0x07 && storedFirstHid->usage == 0x04 &&
            storedChord->controls[1].element.persistentKey == "key-b"));
    static_cast<void>(context.expectEq(
        "captured binding reports its weak synthetic device identity",
        Action::Types::Binding::Status::WeakIdentity,
        processor.bindingStatus(edit.ok() ? edit.value().id : Action::Types::Binding::Id{})));

    auto cancelResult = Action::BindingSession::createCaptureOnly(processor, fixture.frame, "test.action", options);
    if(!context.expectTrue("second binding session starts", cancelResult.ok()))
    {
        return;
    }
    Action::BindingSession cancelSession = std::move(cancelResult).value();
    const auto cancelStatus = cancelSession.cancel();
    static_cast<void>(context.expectTrue(
        "cancelling releases the capture context without editing the profile",
        cancelStatus.ok() && processor.profile().bindings().size() == 1 &&
            processor.bindingStatus(edit.ok() ? edit.value().id : Action::Types::Binding::Id{}) == Action::Types::Binding::Status::WeakIdentity));
}

/// @brief Keeps device-local generic controls scoped during capture and evaluation.
void testGenericBindingScope(TestSupport::Context &context)
{
    Input::Types::Configuration configuration{};
    configuration.enabledBackends.emplace();
    configuration.captureDeviceStates = false;

    Input::System input;
    Input::Synthetic::Source source;
    if(!context.expectTrue("generic action Input system opens", input.open(configuration).ok()) ||
       !context.expectTrue("generic action source attaches", source.attach(input).ok()))
    {
        return;
    }

    constexpr Input::Types::StandardId genericButton = Input::Standard::Generic::button(1);
    constexpr Input::Types::HidControlId firstHid{.usagePage = 9, .usage = 1};
    constexpr Input::Types::HidControlId secondHid{.usagePage = 9, .usage = 2};
    const Input::Types::SyntheticDeviceDescription firstDescription{
        .name = "Generic Controller One",
        .persistentKey = "action:generic-controller-one",
        .elements =
            {{.name = "Button 1",
              .persistentKey = "action:generic-button-one",
              .identity = {.standard = genericButton, .hid = firstHid},
              .categories = Input::Types::ControlCategory::Button,
              .kind = Input::Types::ValueKind::Boolean}},
    };
    const Input::Types::SyntheticDeviceDescription secondDescription{
        .name = "Generic Controller Two",
        .persistentKey = "action:generic-controller-two",
        .elements =
            {{.name = "Button 1",
              .persistentKey = "action:generic-button-two",
              .identity = {.standard = genericButton, .hid = secondHid},
              .categories = Input::Types::ControlCategory::Button,
              .kind = Input::Types::ValueKind::Boolean}},
    };
    const auto firstDevice = source.addDevice(firstDescription);
    const auto secondDevice = source.addDevice(secondDescription);
    if(!context.expectTrue("generic action devices register", firstDevice.ok() && secondDevice.ok()))
    {
        return;
    }

    const auto firstElement = source.findElement(firstDevice.value(), "action:generic-button-one");
    const auto secondElement = source.findElement(secondDevice.value(), "action:generic-button-two");
    if(!context.expectTrue("generic action controls resolve", firstElement.ok() && secondElement.ok()))
    {
        return;
    }

    Input::Types::Frame frame;
    if(!context.expectTrue("generic action baseline captures", input.capture(frame).ok()))
    {
        return;
    }
    const auto devices = input.devices();
    if(!context.expectTrue("generic action descriptors are available", devices.ok()))
    {
        return;
    }

    Action::Types::Binding::CaptureOptions options{
        .controlKind = Input::Types::ControlKind::Button,
        .timeout = Action::Types::Seconds{2.0F},
    };
    auto captureResult = Action::BindingCapture::create(frame, options);
    if(!context.expectTrue("generic control capture starts", captureResult.ok()))
    {
        return;
    }
    Action::BindingCapture capture = std::move(captureResult).value();

    static_cast<void>(context.expectTrue("first generic control presses", source.setAbsoluteValue(firstElement.value(), true).ok()));
    static_cast<void>(context.expectTrue("generic press frame captures", input.capture(frame).ok()));
    auto captureState = capture.update(frame, devices.value(), Action::Types::Seconds{0.016F});
    static_cast<void>(context.expectTrue(
        "generic capture waits for release",
        captureState.ok() && captureState.value() == Action::Types::Binding::CaptureState::Collecting));

    static_cast<void>(context.expectTrue("first generic control releases", source.setAbsoluteValue(firstElement.value(), false).ok()));
    static_cast<void>(context.expectTrue("generic release frame captures", input.capture(frame).ok()));
    captureState = capture.update(frame, devices.value(), Action::Types::Seconds{0.016F});
    const Action::Types::Binding::Captured *captured = capture.result();
    const auto *capturedChord = captured == nullptr ? nullptr : std::get_if<Action::Types::Binding::CapturedChord>(&captured->source);
    const Action::Types::Binding::ControlSelector *selector =
        capturedChord == nullptr || capturedChord->controls.empty() ? nullptr : &capturedChord->controls.front();
    static_cast<void>(context.expectTrue(
        "generic capture retains its device and full HID identity",
        captureState.ok() && captureState.value() == Action::Types::Binding::CaptureState::Captured && selector != nullptr &&
            selector->device.persistentKey == "action:generic-controller-one" && selector->element.standard == genericButton &&
            selector->element.hid == firstHid && !selector->element.persistentKey.has_value()));
    if(selector == nullptr)
    {
        return;
    }

    // Synthetic identity is model-only, so the exact-device selector stays unresolved.
    Action::MapDefinition scopedDefinition = baseDefinition({{.key = "generic.button", .kind = Action::Types::ActionKind::Button}});
    scopedDefinition.bindings.push_back({
        .actionKey = "generic.button",
        .source = Action::Types::Binding::Chord{.controls = {*selector}, .gesture = Action::Types::Binding::Press{}},
    });
    auto scopedMapResult = Action::Map::create(std::move(scopedDefinition));
    if(!context.expectTrue("device-scoped generic map creates", scopedMapResult.ok()))
    {
        return;
    }
    Action::Map scopedMap = std::move(scopedMapResult).value();
    const auto scopedAction = scopedMap.findAction("generic.button");
    auto scopedProfile = scopedMap.makeDefaultProfile();
    if(!context.expectTrue("device-scoped generic profile creates", scopedAction.has_value() && scopedProfile.ok()))
    {
        return;
    }
    auto scopedProcessorResult = Action::Processor::create(scopedMap, std::move(scopedProfile).value());
    if(!context.expectTrue("device-scoped generic processor creates", scopedProcessorResult.ok()))
    {
        return;
    }
    Action::Processor scopedProcessor = std::move(scopedProcessorResult).value();
    static_cast<void>(scopedProcessor.update(frame, devices.value(), Action::Types::Seconds{0.016F}));
    static_cast<void>(context.expectEq(
        "model-only generic device identity stays unresolved",
        Action::Types::Binding::Status::WeakIdentity,
        scopedProcessor.bindingStatus({1})));

    static_cast<void>(context.expectTrue("other generic device presses", source.setAbsoluteValue(secondElement.value(), true).ok()));
    static_cast<void>(context.expectTrue("other-device frame captures", input.capture(frame).ok()));
    static_cast<void>(scopedProcessor.update(frame, devices.value(), Action::Types::Seconds{0.016F}));
    static_cast<void>(context.expectTrue(
        "same generic ordinal on another device does not match the unresolved binding",
        scopedAction.has_value() && scopedProcessor.state(*scopedAction) != nullptr && !scopedProcessor.state(*scopedAction)->active));

    static_cast<void>(context.expectTrue("selected generic device presses", source.setAbsoluteValue(firstElement.value(), true).ok()));
    static_cast<void>(context.expectTrue("selected-device frame captures", input.capture(frame).ok()));
    static_cast<void>(scopedProcessor.update(frame, devices.value(), Action::Types::Seconds{0.016F}));
    static_cast<void>(context.expectTrue(
        "selected generic device remains unresolved without a strong identity",
        scopedAction.has_value() && scopedProcessor.state(*scopedAction) != nullptr && !scopedProcessor.state(*scopedAction)->active));

    // A manually authored Generic selector without a device remains unresolved.
    const Action::Types::Binding::ControlSelector unscopedGeneric = Action::Types::Binding::ControlSelector::matching(
        {},
        {.standard = genericButton, .controlKind = Input::Types::ControlKind::Button, .valueKind = Input::Types::ValueKind::Boolean});
    Action::MapDefinition unscopedDefinition = baseDefinition({{.key = "generic.unscoped", .kind = Action::Types::ActionKind::Button}});
    unscopedDefinition.bindings.push_back({
        .actionKey = "generic.unscoped",
        .source = Action::Types::Binding::Chord{.controls = {unscopedGeneric}, .gesture = Action::Types::Binding::Press{}},
    });
    auto unscopedMapResult = Action::Map::create(std::move(unscopedDefinition));
    if(!context.expectTrue("unscoped generic map creates", unscopedMapResult.ok()))
    {
        return;
    }
    Action::Map unscopedMap = std::move(unscopedMapResult).value();
    auto unscopedProfile = unscopedMap.makeDefaultProfile();
    if(!context.expectTrue("unscoped generic profile creates", unscopedProfile.ok()))
    {
        return;
    }
    auto unscopedProcessorResult = Action::Processor::create(unscopedMap, std::move(unscopedProfile).value());
    if(!context.expectTrue("unscoped generic processor creates", unscopedProcessorResult.ok()))
    {
        return;
    }
    Action::Processor unscopedProcessor = std::move(unscopedProcessorResult).value();
    static_cast<void>(unscopedProcessor.update(frame, devices.value(), Action::Types::Seconds{0.016F}));
    static_cast<void>(context.expectEq(
        "unscoped generic binding reports weak identity",
        Action::Types::Binding::Status::WeakIdentity,
        unscopedProcessor.bindingStatus({1})));

    static_cast<void>(source.detach());
    static_cast<void>(input.close());
}
