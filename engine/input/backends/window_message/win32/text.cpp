/// @file text.cpp
/// @brief Win32 UTF-16 and IME text publication.

#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/backends/window_message/win32/internal/text.h"

#include "unicode/unicode.h"

#include <algorithm>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <imm.h>

namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
{
    namespace Types = ::GameWIP::Input::Types;
    using ::GameWIP::Input::Platform::Win32::now;
    using ::GameWIP::Input::Platform::Win32::surfaceValue;

    /// ------------------------------------------------------------
    /// Text input
    /// ------------------------------------------------------------

    [[nodiscard]] static bool validScalar(char32_t scalar) noexcept
    {
        return scalar <= 0x10FFFF && (scalar < 0xD800 || scalar > 0xDFFF);
    }

    void appendTextUtf8(
        SystemState &state,
        AttachmentState &attachment,
        std::string_view utf8,
        Types::EventKind kind,
        std::size_t selectionStartBytes,
        std::size_t selectionLengthBytes,
        bool canceled) noexcept
    {
        if(!state.textEnabled)
        {
            return;
        }

        // Validate the UTF-8 text before creating an event.
        if(GameWIP::Unicode::Utf8::validate(utf8).outcome != GameWIP::Unicode::Types::ValidationOutcome::Valid)
        {
            state.recordInvalidReport(
                GameWIP::Status::Types::Code::InvalidEncoding,
                "Win32 text input is not valid UTF-8.",
                Types::BackendKind::Win32WindowMessage);
            return;
        }

        // Enforce the pending-text limit for committed input.
        const bool committed = kind == Types::EventKind::TextCommitted;
        if(committed && (state.pendingTextUtf8.size() > state.configuration.maximumPendingTextBytes ||
                         utf8.size() > state.configuration.maximumPendingTextBytes - state.pendingTextUtf8.size()))
        {
            state.pendingDiscontinuity = true;
            return;
        }

        // Publish the event and retain committed text for the session.
        try
        {
            Types::Event event{
                .timestamp = now(),
                .kind = kind,
                .cause = Types::EventCause::Reported,
                .data =
                    Types::TextEvent{
                        .surface = Types::SurfaceId{surfaceValue(attachment.windowHandle)},
                        .utf8 = std::string(utf8),
                        .selectionStartBytes = selectionStartBytes,
                        .selectionLengthBytes = selectionLengthBytes,
                        .canceled = canceled,
                    },
            };
            const std::uint64_t droppedEvents = state.pendingDroppedEvents;
            state.appendEvent(std::move(event));

            if(state.pendingDroppedEvents != droppedEvents)
            {
                return;
            }

            if(committed)
            {
                state.pendingTextUtf8.append(utf8);
            }
        }
        catch(const std::bad_alloc &)
        {
            state.pendingDiscontinuity = true;
        }
    }

    void appendText(SystemState &state, AttachmentState &attachment, char32_t scalar) noexcept
    {
        // Reject invalid Unicode scalars before encoding.
        if(!validScalar(scalar))
        {
            state.recordInvalidReport(
                GameWIP::Status::Types::Code::InvalidScalar,
                "Win32 text input contains an invalid Unicode scalar.",
                Types::BackendKind::Win32WindowMessage);
            return;
        }

        // Encode the scalar and reject conversion failures.
        const auto encoded = GameWIP::Unicode::Utf8::encodeScalar(scalar);
        if(encoded.outcome != GameWIP::Unicode::Types::EncodeOutcome::Encoded)
        {
            state.recordInvalidReport(
                GameWIP::Status::Types::Code::EncodingFailed,
                "Win32 text input could not be encoded as UTF-8.",
                Types::BackendKind::Win32WindowMessage);
            return;
        }

        // Publish the encoded character as committed text.
        appendTextUtf8(state, attachment, std::string_view(encoded.bytes.data(), encoded.byteCount), Types::EventKind::TextCommitted);
    }

    void appendImeText(
        SystemState &state,
        AttachmentState &attachment,
        HIMC context,
        DWORD compositionFlag,
        Types::EventKind kind,
        LONG cursorPosition) noexcept
    {
        // Query and validate the native UTF-16 composition size.
        const LONG byteCount = ImmGetCompositionStringW(context, compositionFlag, nullptr, 0);
        if(byteCount < 0 || (byteCount % static_cast<LONG>(sizeof(wchar_t))) != 0)
        {
            state.recordInvalidReport(
                GameWIP::Status::Types::Code::InvalidData,
                "The IME returned an invalid UTF-16 composition size.",
                Types::BackendKind::Win32WindowMessage);
            return;
        }

        try
        {
            // Read and validate the composition code units.
            const std::size_t codeUnitCount = static_cast<std::size_t>(byteCount) / sizeof(wchar_t);
            std::vector<char16_t> codeUnits(codeUnitCount);
            if(byteCount != 0 && ImmGetCompositionStringW(context, compositionFlag, codeUnits.data(), static_cast<DWORD>(byteCount)) != byteCount)
            {
                state.recordInvalidReport(
                    GameWIP::Status::Types::Code::PartialRead,
                    "The IME returned fewer UTF-16 composition bytes than requested.",
                    Types::BackendKind::Win32WindowMessage);
                return;
            }

            const std::span<const char16_t> text(codeUnits.data(), codeUnits.size());
            if(GameWIP::Unicode::Utf16::validate(text).outcome != GameWIP::Unicode::Types::ValidationOutcome::Valid)
            {
                state.recordInvalidReport(
                    GameWIP::Status::Types::Code::InvalidEncoding,
                    "The IME returned malformed UTF-16 composition text.",
                    Types::BackendKind::Win32WindowMessage);
                return;
            }

            const auto measurement = GameWIP::Unicode::Utf16::measureToUtf8(text);
            if(measurement.outcome != GameWIP::Unicode::Types::MeasureOutcome::Measured)
            {
                state.recordInvalidReport(
                    GameWIP::Status::Types::Code::InvalidEncoding,
                    "The IME composition could not be measured as UTF-8.",
                    Types::BackendKind::Win32WindowMessage);
                return;
            }

            // Convert the composition to UTF-8 and map its selection offset.
            std::string utf8(measurement.requiredBytes, '\0');
            const auto conversion = GameWIP::Unicode::Utf16::convertToUtf8(text, std::span<char>(utf8.data(), utf8.size()));
            if(conversion.outcome != GameWIP::Unicode::Types::ConversionOutcome::Converted)
            {
                state.recordInvalidReport(
                    GameWIP::Status::Types::Code::EncodingFailed,
                    "The IME composition could not be converted to UTF-8.",
                    Types::BackendKind::Win32WindowMessage);
                return;
            }
            std::size_t selectionStartBytes = 0;
            if(cursorPosition > 0)
            {
                const std::size_t cursor = std::min<std::size_t>(static_cast<std::size_t>(cursorPosition), codeUnits.size());
                const auto prefix = GameWIP::Unicode::Utf16::measureToUtf8(text.first(cursor));
                if(prefix.outcome == GameWIP::Unicode::Types::MeasureOutcome::Measured)
                {
                    selectionStartBytes = prefix.requiredBytes;
                }
            }

            // Publish the validated composition text.
            appendTextUtf8(state, attachment, utf8, kind, selectionStartBytes);
        }
        catch(const std::bad_alloc &)
        {
            state.pendingDiscontinuity = true;
        }
    }

    void handleUtf16(SystemState &state, AttachmentState &attachment, char16_t codeUnit) noexcept
    {
        const bool high = codeUnit >= 0xD800 && codeUnit <= 0xDBFF;
        const bool low = codeUnit >= 0xDC00 && codeUnit <= 0xDFFF;

        // Keep a high surrogate until its matching low surrogate arrives.
        if(high)
        {
            if(attachment.windowMessages.pendingHighSurrogate != 0)
            {
                state.recordInvalidReport(
                    GameWIP::Status::Types::Code::IncompleteEncoding,
                    "A second UTF-16 high surrogate arrived before the prior one was completed.",
                    Types::BackendKind::Win32WindowMessage);
            }
            attachment.windowMessages.pendingHighSurrogate = codeUnit;
            return;
        }

        // Combine a valid surrogate pair into one Unicode scalar.
        if(low)
        {
            if(attachment.windowMessages.pendingHighSurrogate == 0)
            {
                state.recordInvalidReport(
                    GameWIP::Status::Types::Code::InvalidEncoding,
                    "A UTF-16 low surrogate arrived without a preceding high surrogate.",
                    Types::BackendKind::Win32WindowMessage);
                return;
            }
            const char32_t scalar = static_cast<char32_t>(
                0x10000U + ((static_cast<std::uint32_t>(attachment.windowMessages.pendingHighSurrogate) - 0xD800U) << 10U) +
                (static_cast<std::uint32_t>(codeUnit) - 0xDC00U));
            attachment.windowMessages.pendingHighSurrogate = 0;
            appendText(state, attachment, scalar);
            return;
        }

        // Reject an unmatched high surrogate before publishing this code unit.
        if(attachment.windowMessages.pendingHighSurrogate != 0)
        {
            attachment.windowMessages.pendingHighSurrogate = 0;
            state.recordInvalidReport(
                GameWIP::Status::Types::Code::IncompleteEncoding,
                "A UTF-16 high surrogate was not followed by a low surrogate.",
                Types::BackendKind::Win32WindowMessage);
        }

        appendText(state, attachment, static_cast<char32_t>(codeUnit));
    }
} // namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
