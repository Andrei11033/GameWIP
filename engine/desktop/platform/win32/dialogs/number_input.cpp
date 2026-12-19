/// @file number_input.cpp
/// @brief Win32 bounded decimal-value dialog.

#include "desktop/internal/results.h"
#include "desktop/platform/dialogs.h"

#include "desktop/internal/desktop_test_hooks.h"
#include "desktop/platform/win32/internal/dialog_helpers.h"
#include "desktop/platform/win32/internal/test_hooks.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <new>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace GameWIP::Desktop::Platform
{
    namespace Win32TestHooks = GameWIP::Desktop::Internal::TestHooks::Win32;

    namespace
    {
        using ErrorCode = GameWIP::Status::Types::Code;
        using NumberInputDescription = Types::Dialogs::NumberInput::Description;
        using NumberInputSelection = Types::Dialogs::NumberInput::Selection;

        inline constexpr int kMessageControl = 1001;
        inline constexpr int kRangeControl = 1002;
        inline constexpr int kValueControl = 1003;
        inline constexpr int kErrorControl = 1004;
        inline constexpr wchar_t kInvalidNumberMessage[] = L"Enter a decimal value within the displayed range.";

        struct NumberInputOperation
        {
            GameWIP::Status::Types::Status status{};
            Types::Dialogs::Outcome outcome = Types::Dialogs::Outcome::Cancelled;
            double value = 0.0;
        };

        struct NumberInputDialogState
        {
            double minimum = 0.0;
            double maximum = 0.0;
            double value = 0.0;
            bool accepted = false;
        };

        class DialogTemplateBuilder final
        {
        public:
            template <typename Value> void append(const Value &value)
            {
                const std::span<const Value> valueBytes{&value, 1};
                const std::span<const std::byte> bytes = std::as_bytes(valueBytes);
                bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
            }

            void alignDword()
            {
                while(bytes_.size() % alignof(DWORD) != 0)
                {
                    bytes_.push_back(std::byte{});
                }
            }

            void appendWord(WORD value)
            {
                append(value);
            }

            void appendText(std::wstring_view text)
            {
                for(const wchar_t character : text)
                {
                    appendWord(static_cast<WORD>(character));
                }
                appendWord(0);
            }

            void appendOrdinalClass(WORD ordinal)
            {
                appendWord(0xFFFF);
                appendWord(ordinal);
            }

            void appendControl(DWORD style, short x, short y, short width, short height, int id, WORD controlClass, std::wstring_view text)
            {
                alignDword();
                const DLGITEMTEMPLATE item{
                    .style = style,
                    .dwExtendedStyle = 0,
                    .x = x,
                    .y = y,
                    .cx = width,
                    .cy = height,
                    .id = static_cast<WORD>(id),
                };
                append(item);
                appendOrdinalClass(controlClass);
                appendText(text);
                appendWord(0);
            }

#if defined(__clang__)
#pragma clang unsafe_buffer_usage begin
#endif
            [[nodiscard]] const DLGTEMPLATE *data() const noexcept
            {
                return reinterpret_cast<const DLGTEMPLATE *>(bytes_.data());
            }
#if defined(__clang__)
#pragma clang unsafe_buffer_usage end
#endif

        private:
            std::vector<std::byte> bytes_{};
        };

        [[nodiscard]] NumberInputResult sharedResult(NumberInputOperation operation)
        {
            const NumberInputSelection selection{operation.outcome, operation.value};
            const bool hasValue = operation.outcome == Types::Dialogs::Outcome::Accepted;
            return GameWIP::Desktop::Internal::resultWithPartial(std::move(operation.status), selection, hasValue);
        }

        [[nodiscard]] bool parseNumber(HWND window, const NumberInputDialogState &state, double &value) noexcept
        {
            std::array<wchar_t, 128> wideText{};
            const UINT wideLength = GetDlgItemTextW(window, kValueControl, wideText.data(), static_cast<int>(wideText.size()));
            if(wideLength == 0 || static_cast<std::size_t>(wideLength) >= wideText.size() - 1)
            {
                return false;
            }

            std::wstring_view text{wideText.data(), wideLength};
            while(!text.empty() && (text.front() == L' ' || text.front() == L'\t'))
            {
                text.remove_prefix(1);
            }
            while(!text.empty() && (text.back() == L' ' || text.back() == L'\t'))
            {
                text.remove_suffix(1);
            }
            if(text.empty())
            {
                return false;
            }

            std::array<char, 128> narrowText{};
            for(std::size_t index = 0; index < text.size(); ++index)
            {
                if(text[index] > 0x7F)
                {
                    return false;
                }
                narrowText[index] = static_cast<char>(text[index]);
            }

            std::string_view input{narrowText.data(), text.size()};
            if(!input.empty() && input.front() == '+')
            {
                input.remove_prefix(1);
            }
            if(input.empty())
            {
                return false;
            }

            const auto parsed = std::from_chars(input.begin(), input.end(), value, std::chars_format::general);
            return parsed.ec == std::errc{} && parsed.ptr == input.end() && std::isfinite(value) && value >= state.minimum && value <= state.maximum;
        }

        INT_PTR CALLBACK numberInputDialogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            auto *state = reinterpret_cast<NumberInputDialogState *>(GetWindowLongPtrW(window, DWLP_USER));
            if(message == WM_INITDIALOG)
            {
                state = reinterpret_cast<NumberInputDialogState *>(lParam);
                SetWindowLongPtrW(window, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
                SetDlgItemTextW(window, kErrorControl, L"");
                SetFocus(GetDlgItem(window, kValueControl));
                SendDlgItemMessageW(window, kValueControl, EM_SETSEL, 0, -1);
                return FALSE;
            }

            if(message == WM_COMMAND)
            {
                const int command = LOWORD(wParam);
                if(command == IDOK && state != nullptr)
                {
                    double parsedValue = 0.0;
                    if(parseNumber(window, *state, parsedValue))
                    {
                        state->value = parsedValue;
                        state->accepted = true;
                        EndDialog(window, IDOK);
                    }
                    else
                    {
                        SetDlgItemTextW(window, kErrorControl, kInvalidNumberMessage);
                        SetFocus(GetDlgItem(window, kValueControl));
                        SendDlgItemMessageW(window, kValueControl, EM_SETSEL, 0, -1);
                    }
                    return TRUE;
                }
                if(command == IDCANCEL)
                {
                    EndDialog(window, IDCANCEL);
                    return TRUE;
                }
            }
            else if(message == WM_CLOSE)
            {
                EndDialog(window, IDCANCEL);
                return TRUE;
            }

            return FALSE;
        }

        [[nodiscard]] bool makeNumberText(double value, std::wstring &text)
        {
            std::array<char, 64> buffer{};
            const auto converted = std::to_chars(std::ranges::begin(buffer), std::ranges::end(buffer), value, std::chars_format::general);
            if(converted.ec != std::errc{})
            {
                return false;
            }
            text.assign(buffer.data(), converted.ptr);
            return true;
        }

        [[nodiscard]] bool makeRangeText(double minimum, double maximum, std::wstring &text)
        {
            std::wstring minimumText;
            std::wstring maximumText;
            if(!makeNumberText(minimum, minimumText) || !makeNumberText(maximum, maximumText))
            {
                return false;
            }

            text = L"Allowed range: [";
            text += minimumText;
            text += L", ";
            text += maximumText;
            text += L']';
            return true;
        }

        void buildDialogTemplate(
            DialogTemplateBuilder &builder,
            std::wstring_view title,
            std::wstring_view message,
            std::wstring_view range,
            std::wstring_view initialText)
        {
            const DLGTEMPLATE dialog{
                .style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT,
                .dwExtendedStyle = WS_EX_DLGMODALFRAME,
                .cdit = 6,
                .x = 0,
                .y = 0,
                .cx = 340,
                .cy = 136,
            };
            builder.append(dialog);
            builder.appendWord(0); // No menu.
            builder.appendWord(0); // Use the system dialog class.
            builder.appendText(title);
            builder.appendWord(9);
            builder.appendText(L"Segoe UI");

            builder.appendControl(WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 12, 316, 30, kMessageControl, 0x0082, message);
            builder.appendControl(WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 45, 316, 16, kRangeControl, 0x0082, range);
            builder
                .appendControl(WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_RIGHT, 12, 65, 316, 18, kValueControl, 0x0081, initialText);
            builder.appendControl(WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 87, 316, 14, kErrorControl, 0x0082, {});
            builder.appendControl(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 220, 108, 56, 18, IDOK, 0x0080, L"OK");
            builder.appendControl(WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 282, 108, 56, 18, IDCANCEL, 0x0080, L"Cancel");
        }

        [[nodiscard]] NumberInputOperation runNativeDialog(const NumberInputDescription &description) noexcept
        {
            NumberInputOperation operation{};
            try
            {
                std::wstring title;
                std::wstring message;
                std::wstring rangeText;
                std::wstring initialText;
                operation.status = Win32::convertText(description.title, title);
                if(operation.status.ok())
                {
                    operation.status = Win32::convertText(description.message, message);
                }
                if(operation.status.ok() &&
                   (!makeRangeText(description.minimum, description.maximum, rangeText) || !makeNumberText(description.initialValue, initialText)))
                {
                    operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::InvalidData);
                }
                if(!operation.status.ok())
                {
                    return operation;
                }

                DialogTemplateBuilder builder;
                buildDialogTemplate(builder, title, message, rangeText, initialText);
                NumberInputDialogState state{
                    .minimum = description.minimum,
                    .maximum = description.maximum,
                    .value = description.initialValue,
                };
                SetLastError(ERROR_SUCCESS);
                const INT_PTR result = DialogBoxIndirectParamW(
                    GetModuleHandleW(nullptr),
                    builder.data(),
                    Win32::ownerHandle(description.owner),
                    &numberInputDialogProc,
                    reinterpret_cast<LPARAM>(&state));
                if(result == -1)
                {
                    operation.status = GameWIP::Desktop::Internal::statusFor(
                        ErrorCode::NativeFailure,
                        static_cast<std::int64_t>(GetLastError()),
                        GameWIP::Status::Types::NativeCodeDomain::Win32Error,
                        "DialogBoxIndirectParamW failed");
                    return operation;
                }

                if(state.accepted)
                {
                    operation.outcome = Types::Dialogs::Outcome::Accepted;
                    operation.value = state.value;
                }
            }
            catch(const std::bad_alloc &)
            {
                operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::OutOfMemory);
            }
            catch(...)
            {
                operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::Unknown);
            }
            return operation;
        }
    } // namespace

    NumberInputResult showNumberInput(const NumberInputDescription &description) noexcept
    {
        NumberInputOperation operation{};
#if DESKTOP_INTERNAL_TEST_HOOKS
        Win32TestHooks::NumberInputResponse response{};
        const bool simulated = GameWIP::Desktop::Internal::consumeNumberInputResponse(response);
        if(simulated)
        {
            try
            {
                Win32TestHooks::NumberInputSnapshot snapshot{};
                operation.status = Win32::convertText(description.title, snapshot.title);
                if(operation.status.ok())
                {
                    operation.status = Win32::convertText(description.message, snapshot.message);
                }
                if(operation.status.ok() && !makeRangeText(description.minimum, description.maximum, snapshot.range))
                {
                    operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::InvalidData);
                }
                if(!operation.status.ok())
                {
                    return sharedResult(std::move(operation));
                }
                snapshot.initialValue = description.initialValue;
                snapshot.minimum = description.minimum;
                snapshot.maximum = description.maximum;
                GameWIP::Desktop::Internal::recordNumberInputSnapshot(std::move(snapshot));

                if(GameWIP::Desktop::Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::Allocation))
                {
                    operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::OutOfMemory);
                    return sharedResult(std::move(operation));
                }
                if(GameWIP::Desktop::Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::DialogNativeOperation))
                {
                    operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::NativeFailure);
                    return sharedResult(std::move(operation));
                }
                if(response.accepted)
                {
                    if(!std::isfinite(response.value) || response.value < description.minimum || response.value > description.maximum ||
                       GameWIP::Desktop::Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::DialogResult))
                    {
                        operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::NativeFailure);
                    }
                    else
                    {
                        operation.outcome = Types::Dialogs::Outcome::Accepted;
                        operation.value = response.value;
                    }
                }
                return sharedResult(std::move(operation));
            }
            catch(const std::bad_alloc &)
            {
                operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::OutOfMemory);
                return sharedResult(std::move(operation));
            }
            catch(...)
            {
                operation.status = GameWIP::Desktop::Internal::statusFor(ErrorCode::Unknown);
                return sharedResult(std::move(operation));
            }
        }
#endif
        return sharedResult(runNativeDialog(description));
    }
} // namespace GameWIP::Desktop::Platform
