/// @file desktop_number_input_tests.inl
/// @brief Bounded decimal-value dialog contract tests.

#if DESKTOP_INTERNAL_TEST_HOOKS

namespace NumberInputDialogs = Desktop::Types::Dialogs::NumberInput;

void testNumberInputDialog(TestSupport::Context &context)
{
    Win32TestHooks::resetDialogState();

    using StatusCode = GameWIP::Status::Types::Code;
    NumberInputDialogs::Description description{
        .title = "Set threshold",
        .message = "Enter a value between zero and one.",
        .initialValue = 0.5,
        .minimum = 0.0,
        .maximum = 1.0,
    };

    static_cast<void>(context.expectEq(
        "number prompt requires instructions",
        StatusCode::InvalidArgument,
        Desktop::Dialogs::showNumberInput({.title = "Value", .initialValue = 0.5, .minimum = 0.0, .maximum = 1.0}).status().code()));
    static_cast<void>(context.expectEq(
        "number prompt rejects a reversed range",
        StatusCode::InvalidArgument,
        Desktop::Dialogs::showNumberInput({.message = "Value", .initialValue = 0.5, .minimum = 1.0, .maximum = 0.0}).status().code()));
    static_cast<void>(context.expectEq(
        "number prompt rejects an initial value outside the range",
        StatusCode::InvalidArgument,
        Desktop::Dialogs::showNumberInput({.message = "Value", .initialValue = 2.0, .minimum = 0.0, .maximum = 1.0}).status().code()));
    static_cast<void>(context.expectEq(
        "number prompt rejects non-finite bounds",
        StatusCode::InvalidArgument,
        Desktop::Dialogs::showNumberInput({
                                              .message = "Value",
                                              .initialValue = 0.5,
                                              .minimum = 0.0,
                                              .maximum = std::numeric_limits<double>::infinity(),
                                          })
            .status()
            .code()));
    description.message = std::string_view{"bad\0message", 11};
    static_cast<void>(context.expectEq(
        "number prompt rejects embedded NUL",
        StatusCode::InvalidArgument,
        Desktop::Dialogs::showNumberInput(description).status().code()));

    description.message = "Enter a value between zero and one.";
    Win32TestHooks::completeNextNumberInput({.value = 0.75, .accepted = true});
    const auto accepted = Desktop::Dialogs::showNumberInput(description);
    if(!context.expectTrue("accepted decimal value succeeds", accepted.ok()))
    {
        return;
    }
    static_cast<void>(context.expectEq("number prompt returns the entered value", 0.75, accepted.value().value));
    static_cast<void>(context.expectEq("number prompt reports acceptance", Desktop::Types::Dialogs::Outcome::Accepted, accepted.value().outcome));
    const Win32TestHooks::NumberInputSnapshot &snapshot = Win32TestHooks::lastNumberInputSnapshot();
    static_cast<void>(context.expectTrue(
        "number prompt displays its inclusive range and forwards its bounds",
        snapshot.title == L"Set threshold" && snapshot.message == L"Enter a value between zero and one." &&
            snapshot.range == L"Allowed range: [0, 1]" && snapshot.initialValue == 0.5 && snapshot.minimum == 0.0 && snapshot.maximum == 1.0));

    Win32TestHooks::completeNextNumberInput({.accepted = false});
    const auto cancelled = Desktop::Dialogs::showNumberInput(description);
    static_cast<void>(context.expectTrue(
        "number prompt cancellation is a successful user outcome",
        cancelled.ok() && cancelled.value().outcome == Desktop::Types::Dialogs::Outcome::Cancelled));

    Win32TestHooks::completeNextNumberInput({.value = 2.0, .accepted = true});
    const auto outOfRange = Desktop::Dialogs::showNumberInput(description);
    static_cast<void>(context.expectEq("out-of-range native result is rejected", StatusCode::NativeFailure, outOfRange.status().code()));

    Win32TestHooks::completeNextNumberInput({.value = 0.5, .accepted = true});
    Desktop::Internal::TestHooks::failNext(Desktop::Internal::TestHooks::FailurePoint::Allocation);
    const auto allocationFailure = Desktop::Dialogs::showNumberInput(description);
    static_cast<void>(context.expectEq("number prompt allocation failure maps", StatusCode::OutOfMemory, allocationFailure.status().code()));

    Win32TestHooks::completeNextNumberInput({.value = 0.5, .accepted = true});
    Desktop::Internal::TestHooks::failNext(Desktop::Internal::TestHooks::FailurePoint::DialogNativeOperation);
    const auto nativeFailure = Desktop::Dialogs::showNumberInput(description);
    static_cast<void>(context.expectEq("number prompt native failure maps", StatusCode::NativeFailure, nativeFailure.status().code()));
}

#endif
