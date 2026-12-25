/// @file provider.cpp
/// @brief Processes Win32 window pointer, keyboard fallback, and text messages.

#include "input/backends/window_message/win32/internal/provider.h"
#include "input/backends/window_message/win32/internal/text.h"

#include "input/platform/win32/internal/device_helpers.h"

#include <cstdint>
#include <new>
#include <string_view>

#include <windowsx.h>
#include <imm.h>

namespace GameWIP::Input::Platform::Win32
{
    namespace Text = ::GameWIP::Input::Internal::Backends::WindowMessage::Win32;

    GameWIP::Status::Types::Status handleWindowMessage(
        SystemState &state,
        AttachmentState &attachment,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept
    {
        if(!attachment.windowMessages.enabled)
        {
            return {};
        }

        try
        {
            // Publish the Window pointer position.
            if(message == WM_MOUSEMOVE)
            {
                if(DeviceBinding *pointer = findDevice(attachment, Types::BackendKind::Win32WindowMessage, Types::DeviceCategory::Pointer, 0);
                   pointer != nullptr)
                {
                    if(ElementBinding *position = findRole(*pointer, ElementRole::PointerPosition); position != nullptr)
                    {
                        publish(
                            state,
                            position->id,
                            Types::Vector2I64{static_cast<std::int64_t>(GET_X_LPARAM(lParam)), static_cast<std::int64_t>(GET_Y_LPARAM(lParam))},
                            false);
                    }
                }
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }

            // Queue Window keyboard transitions as a fallback source.
            if(attachment.windowMessages.enabled &&
               (message == WM_KEYDOWN || message == WM_KEYUP || message == WM_SYSKEYDOWN || message == WM_SYSKEYUP))
            {
                const auto scanCode = static_cast<unsigned int>((static_cast<std::uintptr_t>(lParam) >> 16U) & 0xFFU);
                const bool extended = (static_cast<std::uintptr_t>(lParam) & (std::uintptr_t{1} << 24U)) != 0;
                RAWKEYBOARD keyboard{};
                keyboard.MakeCode = static_cast<USHORT>(scanCode);
                keyboard.Flags = extended ? RI_KEY_E0 : 0;
                keyboard.VKey = static_cast<USHORT>(wParam);
                if(keyboard.VKey == VK_PAUSE)
                {
                    keyboard.Flags |= RI_KEY_E1;
                }

                const std::uint32_t usage = rawKeyboardUsage(keyboard);
                queueWindowKeyboardTransition(
                    state,
                    attachment,
                    usage,
                    extended,
                    message == WM_KEYDOWN || message == WM_SYSKEYDOWN,
                    static_cast<std::uint32_t>(GetMessageTime()));
                return GameWIP::Status::Types::Status{};
            }

            // Forward text and IME composition.
            if(message == WM_IME_STARTCOMPOSITION)
            {
                Text::appendTextUtf8(state, {}, Types::EventKind::CompositionStarted);
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }

            if(message == WM_IME_COMPOSITION)
            {
                void *const currentWindowHandle = state.activeWindowHandle != nullptr ? state.activeWindowHandle : attachment.windowHandle;
                const HWND window = reinterpret_cast<HWND>(currentWindowHandle);
                HIMC context = ImmGetContext(window);
                if(context != nullptr)
                {
                    const auto composition = static_cast<ULONG_PTR>(lParam);
                    const LONG cursorPosition =
                        (composition & static_cast<ULONG_PTR>(GCS_CURSORPOS)) != 0 ? ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0) : 0;
                    if((composition & static_cast<ULONG_PTR>(GCS_RESULTSTR)) != 0)
                    {
                        Text::appendImeText(state, context, GCS_RESULTSTR, Types::EventKind::TextCommitted);
                    }

                    if((composition & static_cast<ULONG_PTR>(GCS_COMPSTR)) != 0)
                    {
                        Text::appendImeText(state, context, GCS_COMPSTR, Types::EventKind::CompositionUpdated, cursorPosition);
                    }
                    ImmReleaseContext(window, context);
                }
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }

            if(message == WM_IME_ENDCOMPOSITION)
            {
                Text::appendTextUtf8(state, {}, Types::EventKind::CompositionFinished);
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }

            if(message == WM_CHAR)
            {
                Text::handleUtf16(state, attachment, static_cast<char16_t>(wParam));
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }

            if(message == WM_UNICHAR)
            {
                if(wParam != UNICODE_NOCHAR)
                {
                    if(attachment.windowMessages.pendingHighSurrogate != 0)
                    {
                        attachment.windowMessages.pendingHighSurrogate = 0;
                        state.recordInvalidReport(
                            Code::IncompleteEncoding,
                            "WM_UNICHAR replaced an unmatched UTF-16 high surrogate.",
                            Types::BackendKind::Win32WindowMessage);
                    }
                    Text::appendText(state, static_cast<char32_t>(wParam));
                }
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            return status(Code::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Platform::Win32
