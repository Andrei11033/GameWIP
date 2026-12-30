/// @file input.cpp
/// @brief Win32 Input mapping and Desktop attachment validation.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "validation/tests/input/platform.h"
#include "validation/tests/input/input_configuration.h"

#include "desktop/window/events.h"
#include "desktop/native/win32.h"
#include "desktop/window.h"
#include "hid/device/platform/win32/internal/error_mapping.h"
#include "input/backends/hid/win32/internal/failure_policy.h"
#include "input/input.h"
#include "input/query.h"
#include "input/desktop/attachment.h"
#include "input/platform/win32/internal/keyboard_mapping.h"
#include "test_support/test_support.h"

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <variant>

namespace
{
    namespace Desktop = GameWIP::Desktop;
    namespace Input = GameWIP::Input;
    namespace InputTest = GameWIP::Test::InputTests;
    namespace TestSupport = GameWIP::TestSupport;

    /// ------------------------------------------------------------
    /// Keyboard mapping
    /// ------------------------------------------------------------

    /// @brief Verifies HID fallback classification and unplug error mapping without hardware.
    void testHidFailurePolicy(TestSupport::Context &context)
    {
        namespace HidPolicy = GameWIP::Input::Internal::Backends::Hid::Win32;
        namespace HidErrors = GameWIP::HID::Platform::Win32::Internal;
        using Code = GameWIP::Status::Types::Code;
        using OpenKind = GameWIP::Input::Internal::Backends::Hid::Win32::HidOpenKind;
        using ReadDisposition = HidPolicy::ReadFailureDisposition;

        const Code sharingViolation = HidErrors::errorCode(ERROR_SHARING_VIOLATION, Code::OpenFailed);
        static_cast<void>(context.expectEq("Win32 sharing violation remains an open failure", Code::OpenFailed, sharingViolation));
        static_cast<void>(context.expectTrue(
            "sharing-violation-style direct open failure is recovered while Raw Input is active",
            HidPolicy::isRecoveredByRawInputFallback(OpenKind::DeviceConnection, true, sharingViolation)));
        const Code accessDenied = HidErrors::errorCode(ERROR_ACCESS_DENIED, Code::OpenFailed);
        static_cast<void>(context.expectEq("Win32 access denied maps to PermissionDenied", Code::PermissionDenied, accessDenied));
        static_cast<void>(context.expectTrue(
            "access-denied direct open failure is recovered while Raw Input is active",
            HidPolicy::isRecoveredByRawInputFallback(OpenKind::DeviceConnection, true, accessDenied)));
        static_cast<void>(context.expectTrue(
            "busy direct open failure is recovered while Raw Input is active",
            HidPolicy::isRecoveredByRawInputFallback(OpenKind::DeviceConnection, true, Code::ResourceBusy)));
        static_cast<void>(context.expectFalse(
            "direct open failure is not recovered without an active Raw Input route",
            HidPolicy::isRecoveredByRawInputFallback(OpenKind::DeviceConnection, false, Code::OpenFailed)));
        static_cast<void>(context.expectFalse(
            "Raw Input decoder failure is not classified as an active fallback",
            HidPolicy::isRecoveredByRawInputFallback(OpenKind::RawInputDecoder, true, Code::OpenFailed)));

        static_cast<void>(context.expectEq(
            "Win32 device-disconnected error maps to NotFound",
            Code::NotFound,
            HidErrors::errorCode(ERROR_DEVICE_NOT_CONNECTED, Code::OpenFailed)));
        static_cast<void>(context.expectFalse(
            "device disconnect is never hidden by a stale Raw Input fallback flag",
            HidPolicy::isRecoveredByRawInputFallback(OpenKind::DeviceConnection, true, Code::NotFound)));
        static_cast<void>(context.expectEq(
            "device-disconnected read failure invalidates the device",
            ReadDisposition::Disconnect,
            HidPolicy::readFailureDisposition(Code::NotFound)));
        static_cast<void>(context.expectEq(
            "temporary empty read retries without invalidating the device",
            ReadDisposition::Retry,
            HidPolicy::readFailureDisposition(Code::WouldBlock)));
        static_cast<void>(context.expectEq(
            "timed-out read retries without invalidating the device",
            ReadDisposition::Retry,
            HidPolicy::readFailureDisposition(Code::TimedOut)));
        static_cast<void>(context.expectEq(
            "interrupted read retries without invalidating the device",
            ReadDisposition::Retry,
            HidPolicy::readFailureDisposition(Code::Interrupted)));
        static_cast<void>(context.expectEq(
            "busy read retries after marking the capture discontinuous",
            ReadDisposition::RetryAfterDiscontinuity,
            HidPolicy::readFailureDisposition(Code::ResourceBusy)));
        static_cast<void>(context.expectEq(
            "invalid report data is reported without declaring a disconnect",
            ReadDisposition::InvalidReport,
            HidPolicy::readFailureDisposition(Code::InvalidData)));
        static_cast<void>(context.expectEq(
            "unclassified read failures invalidate the device",
            ReadDisposition::Disconnect,
            HidPolicy::readFailureDisposition(Code::ReadFailed)));
    }

    /// @brief Verifies standard and extended Win32 keyboard scan-code mappings.
    void testKeyboardMapping(TestSupport::Context &context)
    {
        using Input::Platform::Win32::isStandardKeyboardUsage;
        using Input::Platform::Win32::keyboardUsageForScanCode;

        // Standard vocabulary boundaries
        static_cast<void>(context.expectTrue("ANSI keyboard usages have standard identities", isStandardKeyboardUsage(0x31)));
        static_cast<void>(context.expectTrue("Application/Menu has a standard identity", isStandardKeyboardUsage(0x65)));
        static_cast<void>(context.expectTrue("keyboard modifiers have standard identities", isStandardKeyboardUsage(0xE7)));
        static_cast<void>(context.expectEq("non-US keys remain HID-only", false, isStandardKeyboardUsage(0x64)));
        static_cast<void>(context.expectEq("extended function keys remain HID-only", false, isStandardKeyboardUsage(0x68)));

        // Modifiers
        static_cast<void>(context.expectEq("left Shift maps to HID Left Shift", std::uint32_t{0xE1}, keyboardUsageForScanCode(0x2A, false, false)));
        static_cast<void>(context.expectEq("right Shift maps to HID Right Shift", std::uint32_t{0xE5}, keyboardUsageForScanCode(0x36, false, false)));
        static_cast<void>(context.expectEq("left Alt maps to HID Left Alt", std::uint32_t{0xE2}, keyboardUsageForScanCode(0x38, false, false)));
        static_cast<void>(
            context.expectEq("right Alt uses its E0-prefixed scan code", std::uint32_t{0xE6}, keyboardUsageForScanCode(0x38, true, false)));

        // Main and numpad keys
        static_cast<void>(context.expectEq("numpad asterisk keeps its scan code", std::uint32_t{0x55}, keyboardUsageForScanCode(0x37, false, false)));
        static_cast<void>(context.expectEq("Space maps to its key usage", std::uint32_t{0x2C}, keyboardUsageForScanCode(0x39, false, false)));
        static_cast<void>(
            context.expectEq("main Enter remains distinct from numpad Enter", std::uint32_t{0x28}, keyboardUsageForScanCode(0x1C, false, false)));
        static_cast<void>(
            context.expectEq("numpad Enter uses its E0-prefixed scan code", std::uint32_t{0x58}, keyboardUsageForScanCode(0x1C, true, false)));
        static_cast<void>(
            context.expectEq("main slash remains distinct from numpad slash", std::uint32_t{0x38}, keyboardUsageForScanCode(0x35, false, false)));
        static_cast<void>(
            context.expectEq("numpad slash uses its E0-prefixed scan code", std::uint32_t{0x54}, keyboardUsageForScanCode(0x35, true, false)));

        // Extended, lock, and function keys
        static_cast<void>(
            context.expectEq("SysRq maps to the Print Screen usage", std::uint32_t{0x46}, keyboardUsageForScanCode(0x54, false, false)));
        static_cast<void>(
            context.expectEq("Non-US backslash keeps its scan code", std::uint32_t{0x64}, keyboardUsageForScanCode(0x56, false, false)));
        static_cast<void>(context.expectEq("Num Lock is not F11", std::uint32_t{0x53}, keyboardUsageForScanCode(0x45, false, false)));
        static_cast<void>(context.expectEq("Scroll Lock is not F12", std::uint32_t{0x47}, keyboardUsageForScanCode(0x46, false, false)));
        static_cast<void>(context.expectEq("F11 maps from scan code 0x57", std::uint32_t{0x44}, keyboardUsageForScanCode(0x57, false, false)));
        static_cast<void>(context.expectEq("F12 maps from scan code 0x58", std::uint32_t{0x45}, keyboardUsageForScanCode(0x58, false, false)));
        static_cast<void>(context.expectEq("F13 maps from scan code 0x64", std::uint32_t{0x68}, keyboardUsageForScanCode(0x64, false, false)));
        static_cast<void>(context.expectEq("F18 maps from scan code 0x69", std::uint32_t{0x6D}, keyboardUsageForScanCode(0x69, false, false)));
        static_cast<void>(context.expectEq("F19 maps from scan code 0x6A", std::uint32_t{0x6E}, keyboardUsageForScanCode(0x6A, false, false)));
        static_cast<void>(context.expectEq("F20 maps from scan code 0x6B", std::uint32_t{0x6F}, keyboardUsageForScanCode(0x6B, false, false)));
        static_cast<void>(context.expectEq("F21 maps from scan code 0x6C", std::uint32_t{0x70}, keyboardUsageForScanCode(0x6C, false, false)));
        static_cast<void>(context.expectEq("F22 maps from scan code 0x6D", std::uint32_t{0x71}, keyboardUsageForScanCode(0x6D, false, false)));
        static_cast<void>(context.expectEq("F23 maps from scan code 0x6E", std::uint32_t{0x72}, keyboardUsageForScanCode(0x6E, false, false)));
        static_cast<void>(context.expectEq("F24 maps from scan code 0x76", std::uint32_t{0x73}, keyboardUsageForScanCode(0x76, false, false)));

        // Pause and Break use distinct native sequences for the same key.
        static_cast<void>(context.expectEq("E1-prefixed Pause maps to Pause", std::uint32_t{0x48}, keyboardUsageForScanCode(0x1D, false, true)));
        static_cast<void>(context.expectEq("E0-prefixed Break maps to Pause", std::uint32_t{0x48}, keyboardUsageForScanCode(0x46, true, false)));
    }

    /// ------------------------------------------------------------
    /// Desktop attachment
    /// ------------------------------------------------------------

    void expectBackendStatus(
        TestSupport::Context &context,
        std::span<const Input::Types::BackendInfo> backends,
        Input::Types::BackendKind backend,
        Input::Types::BackendStatus expected,
        std::string_view description)
    {
        const auto entry = std::find_if(
            backends.begin(),
            backends.end(),
            [backend](const Input::Types::BackendInfo &candidate)
            {
                return candidate.backend == backend;
            });
        static_cast<void>(context.expectTrue(description, entry != backends.end() && entry->status == expected));
    }

    /// @brief Verifies Desktop message forwarding into the Win32 Input attachment.
    void testDesktopAttachment(TestSupport::Context &context)
    {
        Input::System input;
        Desktop::Window window;
        Input::Attachment attachment;

        // Open a hidden Desktop window and attach Input to its event stream.
        Desktop::Types::Description description;
        description.title = "Input validation window";
        description.windowed.clientSize = {320, 200};
        description.activation.visible = false;
        description.activation.requestFocus = false;

        if(!context.expectTrue("Win32 test window opens", window.open(description, Desktop::Events::owned(8)).ok()))
        {
            return;
        }

        if(!context.expectTrue("Win32 Input system opens", input.open(InputTest::windowMessageConfiguration()).ok()))
        {
            return;
        }

        // Check window-bound status before and after the attachment starts.
        const auto initialBackends = input.backends();
        if(!context.expectTrue("Input backend status is available before attachment", initialBackends.ok()))
        {
            return;
        }
        const std::span<const Input::Types::BackendInfo> initialBackendView{initialBackends.value()};
        static_cast<void>(context.expectEq("system reports the complete Windows backend catalog", std::size_t{7}, initialBackendView.size()));
        expectBackendStatus(
            context,
            initialBackendView,
            Input::Types::BackendKind::GameInput,
            Input::Types::BackendStatus::Disabled,
            "unselected GameInput remains disabled");
        expectBackendStatus(
            context,
            initialBackendView,
            Input::Types::BackendKind::Win32Hid,
            Input::Types::BackendStatus::Disabled,
            "unselected HID remains disabled");
        expectBackendStatus(
            context,
            initialBackendView,
            Input::Types::BackendKind::XInput,
            Input::Types::BackendStatus::Disabled,
            "unselected XInput remains disabled");
        expectBackendStatus(
            context,
            initialBackendView,
            Input::Types::BackendKind::Win32RawInput,
            Input::Types::BackendStatus::Disabled,
            "unselected Raw Input remains disabled");
        expectBackendStatus(
            context,
            initialBackendView,
            Input::Types::BackendKind::DirectInput,
            Input::Types::BackendStatus::Disabled,
            "unselected DirectInput remains disabled");
        expectBackendStatus(
            context,
            initialBackendView,
            Input::Types::BackendKind::Win32WindowMessage,
            Input::Types::BackendStatus::NotAttached,
            "selected window-message backend reports NotAttached before attach");

        if(!context.expectTrue("Input attaches to Desktop window", attachment.attach(input, window).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("Win32 attachment reports attached", attachment.isAttached()));
        static_cast<void>(context.expectTrue("Win32 attachment exposes its window surface", attachment.surfaceId(window).isValid()));

        const auto systemBackends = input.backends();
        const auto attachmentBackends = attachment.backends();
        if(context.expectTrue("system backend status includes attached providers", systemBackends.ok()) &&
           context.expectTrue("attachment backend status is available", attachmentBackends.ok()))
        {
            const std::span<const Input::Types::BackendInfo> systemBackendView{systemBackends.value()};
            const std::span<const Input::Types::BackendInfo> attachmentBackendView{attachmentBackends.value()};
            expectBackendStatus(
                context,
                systemBackendView,
                Input::Types::BackendKind::Win32WindowMessage,
                Input::Types::BackendStatus::Enabled,
                "system reports the attached window-message backend as Enabled");
            expectBackendStatus(
                context,
                attachmentBackendView,
                Input::Types::BackendKind::Win32WindowMessage,
                Input::Types::BackendStatus::Enabled,
                "attachment reports its window-message backend as Enabled");
            expectBackendStatus(
                context,
                systemBackendView,
                Input::Types::BackendKind::Win32Hid,
                Input::Types::BackendStatus::Disabled,
                "system retains independent-provider selection status");
            static_cast<void>(context.expectEq("attachment reports only its four backends", std::size_t{4}, attachmentBackends.value().size()));
        }

        // Resolve the native handle and capture the initial device frame.
        const auto nativeHandle = Desktop::Native::Win32::getHandle(window);
        if(!context.expectTrue("Win32 test window exposes a native handle", nativeHandle.ok() && nativeHandle.value().window != nullptr))
        {
            return;
        }

        Input::Attachment competingAttachment;
        const auto competingAttachResult = competingAttachment.attach(input, window);
        static_cast<void>(context.expectTrue(
            "Win32 rejects a second active process attachment",
            !competingAttachResult.ok() && competingAttachResult.status().code() == GameWIP::Status::Types::Code::ResourceBusy));

        Input::Types::Frame frame;
        if(!context.expectTrue("initial Win32 Input capture succeeds", input.capture(frame).ok()))
        {
            return;
        }

        // Forward native window messages and capture their normalized values.
        HWND windowHandle = nativeHandle.value().window;
        static_cast<void>(SendMessageW(windowHandle, WM_MOUSEMOVE, 0, MAKELPARAM(123, 45)));
        static_cast<void>(SendMessageW(windowHandle, WM_CHAR, static_cast<WPARAM>(L'A'), 0));

        const auto messageCapture = input.capture(frame);
        if(!context.expectTrue("Win32 message capture succeeds", messageCapture.ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("Win32 text is forwarded", std::string_view{"A"}, frame.textUtf8()));

        // Verify the aggregate keyboard fallback reports a normalized key state.
        constexpr std::uint32_t kAScanCode = 0x1EU;
        const LPARAM keyDownParameters = static_cast<LPARAM>(1U | (kAScanCode << 16U));
        const ULONG_PTR keyUpBits = static_cast<ULONG_PTR>(keyDownParameters) | (ULONG_PTR{3} << 30U);
        const LPARAM keyUpParameters = static_cast<LPARAM>(keyUpBits);
        static_cast<void>(SendMessageW(windowHandle, WM_KEYDOWN, static_cast<WPARAM>('A'), keyDownParameters));
        const auto pendingKeyDownCapture = input.capture(frame);
        if(!context.expectTrue("Win32 keyboard fallback capture succeeds", pendingKeyDownCapture.ok()))
        {
            return;
        }
        const auto keyDownCapture = input.capture(frame);
        if(!context.expectTrue("Win32 keyboard fallback captures a key press", keyDownCapture.ok()))
        {
            return;
        }

        const auto devicesResult = input.devices();
        if(!context.expectTrue("Win32 devices are queryable", devicesResult.ok()))
        {
            return;
        }
        const std::span<const Input::Types::DeviceInfo> devices = devicesResult.value();
        const auto pointer = Input::Query::findStandard(devices, Input::Standard::Pointer::Position);
        if(!pointer.has_value())
        {
            static_cast<void>(context.expectTrue("window pointer is discoverable", false));
            return;
        }
        static_cast<void>(context.expectTrue("window pointer is discoverable", true));

        const auto key = Input::Query::findStandard(devices, {Input::Types::StandardDomain::Keyboard, 0x04U});
        if(!key.has_value())
        {
            static_cast<void>(context.expectTrue("aggregate keyboard exposes the A key", false));
            return;
        }
        static_cast<void>(context.expectTrue("aggregate keyboard exposes the A key", true));
        const Input::Types::ElementInfo *fallbackKey =
            Input::Query::findElement(devices, Input::Types::ElementSelector{.hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x04}});
        if(context.expectTrue("window-message keyboard descriptor is available", fallbackKey != nullptr))
        {
            static_cast<void>(context.expectTrue(
                "window-message keyboard descriptor reports the Key category",
                Input::Types::hasCategory(fallbackKey->categories, Input::Types::ControlCategory::Key)));
            static_cast<void>(context.expectEq(
                "window-message keyboard control is classified as a button",
                Input::Types::ControlKind::Button,
                fallbackKey->controlKind));
        }
        const Input::Types::Value *keyValue = frame.value(*key);
        const auto *keyPressed = keyValue == nullptr ? nullptr : std::get_if<bool>(keyValue);
        if(context.expectTrue("aggregate keyboard A state is available", keyPressed != nullptr))
        {
            static_cast<void>(context.expectEq("aggregate keyboard reports A pressed", true, *keyPressed));
        }

        // Confirm key release reaches the same aggregate control.
        static_cast<void>(SendMessageW(windowHandle, WM_KEYUP, static_cast<WPARAM>('A'), keyUpParameters));
        const auto pendingKeyUpCapture = input.capture(frame);
        if(!context.expectTrue("Win32 keyboard fallback capture succeeds", pendingKeyUpCapture.ok()))
        {
            return;
        }
        const auto keyUpCapture = input.capture(frame);
        if(!context.expectTrue("Win32 keyboard fallback captures a key release", keyUpCapture.ok()))
        {
            return;
        }
        const Input::Types::Value *releasedKeyValue = frame.value(*key);
        const auto *keyReleased = releasedKeyValue == nullptr ? nullptr : std::get_if<bool>(releasedKeyValue);
        if(context.expectTrue("aggregate keyboard A state remains available", keyReleased != nullptr))
        {
            static_cast<void>(context.expectEq("aggregate keyboard reports A released", false, *keyReleased));
        }

        const Input::Types::Value *positionValue = frame.value(pointer.value());
        const auto *position = positionValue == nullptr ? nullptr : std::get_if<Input::Types::Vector2I64>(positionValue);
        if(context.expectTrue("window pointer position is available", position != nullptr))
        {
            static_cast<void>(context.expectEq("window pointer X coordinate is forwarded", std::int64_t{123}, position->x));
            static_cast<void>(context.expectEq("window pointer Y coordinate is forwarded", std::int64_t{45}, position->y));
        }

        // Detach the event sink before closing its owners.
        static_cast<void>(context.expectTrue("Win32 Input attachment detaches", attachment.detach().ok()));
        const auto detachedBackends = input.backends();
        if(context.expectTrue("system backend status remains available after detach", detachedBackends.ok()))
        {
            expectBackendStatus(
                context,
                std::span<const Input::Types::BackendInfo>{detachedBackends.value()},
                Input::Types::BackendKind::Win32WindowMessage,
                Input::Types::BackendStatus::NotAttached,
                "selected window-message backend returns to NotAttached after detach");
        }
        static_cast<void>(context.expectTrue("Win32 Input system closes", input.close().ok()));
        static_cast<void>(context.expectTrue("Win32 test window closes", window.close().ok()));
    }

    /// @brief Verifies separate Input surfaces for multiple attached Desktop windows.
    void testDesktopMultiWindowAttachment(TestSupport::Context &context)
    {
        Input::System input;
        Desktop::Window mainWindow;
        Desktop::Window toolWindow;
        Input::Attachment attachment;

        Desktop::Types::Description description{};
        description.title = "Input multi-window validation";
        description.windowed.clientSize = {320, 200};
        description.activation.visible = false;
        description.activation.requestFocus = false;

        if(!context.expectTrue("multi-window main test window opens", mainWindow.open(description).ok()) ||
           !context.expectTrue("multi-window tool test window opens", toolWindow.open(description).ok()))
        {
            return;
        }
        if(!context.expectTrue("multi-window Input system opens", input.open(InputTest::windowMessageConfiguration()).ok()))
        {
            return;
        }

        const auto mainSurface = attachment.attach(input, mainWindow);
        const auto toolSurface = attachment.attach(input, toolWindow);
        if(!context.expectTrue("both windows attach to one Input session", mainSurface.ok() && toolSurface.ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "each attached window receives a distinct Input surface",
            mainSurface.value().isValid() && toolSurface.value().isValid() && mainSurface.value() != toolSurface.value()));

        const auto mainHandle = Desktop::Native::Win32::getHandle(mainWindow);
        const auto toolHandle = Desktop::Native::Win32::getHandle(toolWindow);
        if(!context.expectTrue(
               "both attached windows expose native handles",
               mainHandle.ok() && toolHandle.ok() && mainHandle.value().window != nullptr && toolHandle.value().window != nullptr))
        {
            return;
        }

        Input::Types::Frame frame;
        static_cast<void>(SendMessageW(mainHandle.value().window, WM_CHAR, static_cast<WPARAM>(L'A'), 0));
        static_cast<void>(SendMessageW(toolHandle.value().window, WM_CHAR, static_cast<WPARAM>(L'B'), 0));
        if(!context.expectTrue("text from both windows is captured", input.capture(frame).ok()))
        {
            return;
        }
        bool mainTextRouted = false;
        bool toolTextRouted = false;
        for(const Input::Types::Event &event : frame.events())
        {
            if(event.kind != Input::Types::EventKind::TextCommitted)
            {
                continue;
            }
            const auto *text = std::get_if<Input::Types::TextEvent>(&event.data);
            if(text == nullptr)
            {
                continue;
            }
            mainTextRouted |= event.surface == mainSurface.value() && text->utf8 == "A";
            toolTextRouted |= event.surface == toolSurface.value() && text->utf8 == "B";
        }
        static_cast<void>(context.expectTrue("text events retain their originating window surfaces", mainTextRouted && toolTextRouted));

        static_cast<void>(SendMessageW(mainHandle.value().window, WM_KEYDOWN, static_cast<WPARAM>('A'), static_cast<LPARAM>(0x001E0001U)));
        static_cast<void>(SendMessageW(toolHandle.value().window, WM_KEYDOWN, static_cast<WPARAM>('B'), static_cast<LPARAM>(0x00300001U)));
        // Window-message keyboard fallback resolves the queued transition on the next capture.
        static_cast<void>(input.capture(frame));
        if(!context.expectTrue("keys from both windows are captured", input.capture(frame).ok()))
        {
            return;
        }

        const auto devices = input.devices();
        const auto keyA = devices.ok() ? Input::Query::findStandard(devices.value(), Input::Standard::Key::A) : std::nullopt;
        const auto keyB = devices.ok() ? Input::Query::findStandard(devices.value(), Input::Standard::Key::B) : std::nullopt;
        const Input::Types::ElementState *keyAState = keyA.has_value() ? frame.state(*keyA) : nullptr;
        const Input::Types::ElementState *keyBState = keyB.has_value() ? frame.state(*keyB) : nullptr;
        const auto *keyAPressed = keyAState == nullptr ? nullptr : std::get_if<bool>(&keyAState->value);
        const auto *keyBPressed = keyBState == nullptr ? nullptr : std::get_if<bool>(&keyBState->value);
        static_cast<void>(context.expectTrue(
            "keyboard states retain the surface that produced each press",
            keyAPressed != nullptr && *keyAPressed && keyAState->surface == mainSurface.value() && keyBPressed != nullptr && *keyBPressed &&
                keyBState->surface == toolSurface.value()));

        static_cast<void>(SendMessageW(mainHandle.value().window, WM_KILLFOCUS, 0, 0));
        if(!context.expectTrue("main focus loss is captured", input.capture(frame).ok()))
        {
            return;
        }
        keyAState = keyA.has_value() ? frame.state(*keyA) : nullptr;
        keyBState = keyB.has_value() ? frame.state(*keyB) : nullptr;
        keyBPressed = keyBState == nullptr ? nullptr : std::get_if<bool>(&keyBState->value);
        static_cast<void>(context.expectTrue(
            "main focus loss invalidates only its held window controls",
            keyAState != nullptr && keyAState->validity != Input::Types::ValueValidity::Valid && keyBPressed != nullptr && *keyBPressed &&
                keyBState->surface == toolSurface.value()));

        static_cast<void>(context.expectTrue("multi-window Input attachment detaches", attachment.detach().ok()));
        static_cast<void>(context.expectTrue("multi-window Input system closes", input.close().ok()));
        static_cast<void>(context.expectTrue("multi-window main test window closes", mainWindow.close().ok()));
        static_cast<void>(context.expectTrue("multi-window tool test window closes", toolWindow.close().ok()));
    }
} // namespace

namespace GameWIP::Test::InputPlatform
{
    /// ------------------------------------------------------------
    /// Input validation suites
    /// ------------------------------------------------------------

    void registerSuites(TestSupport::Runner &runner)
    {
        runner.runSuite("Win32 HID fallback and disconnect policy", testHidFailurePolicy);
        runner.runSuite("Win32 keyboard scan-code mapping", testKeyboardMapping);
        runner.runSuite("Win32 Desktop attachment", testDesktopAttachment);
        runner.runSuite("Win32 multi-window Desktop attachment", testDesktopMultiWindowAttachment);
    }
} // namespace GameWIP::Test::InputPlatform
