/// @file unicode.cpp
/// @brief Strict Unicode conversion bridge for Win32 Desktop APIs.

#include "desktop/platform/win32/internal/unicode.h"
#include "win32_support/unicode.h"

#include <new>

namespace GameWIP::Desktop::Platform
{
    /// ------------------------------------------------------------
    /// Conversion status and strict text bridges
    /// ------------------------------------------------------------

    /// @brief Maps a Win32 conversion error to the portable encoding failure vocabulary.
    GameWIP::Status::Types::Code unicodeConversionError(DWORD nativeCode, GameWIP::Status::Types::Code malformedEncodingFallback) noexcept
    {
        switch(nativeCode)
        {
        case ERROR_INVALID_PARAMETER:
            return GameWIP::Status::Types::Code::InvalidArgument;
        case ERROR_INSUFFICIENT_BUFFER:
        case ERROR_ARITHMETIC_OVERFLOW:
            return GameWIP::Status::Types::Code::SizeLimitExceeded;
        default:
            return malformedEncodingFallback;
        }
    }

    namespace
    {
        /// @brief Maps shared conversion outcomes to the existing Desktop failure policy.
        [[nodiscard]] bool applyConversionOutcome(GameWIP::Unicode::Types::StringConversionOutcome outcome, DWORD &nativeCode)
        {
            using Outcome = GameWIP::Unicode::Types::StringConversionOutcome;
            if(outcome == Outcome::Converted)
            {
                return true;
            }
            if(outcome == Outcome::OutOfMemory)
            {
                throw std::bad_alloc{};
            }
            nativeCode = outcome == Outcome::SizeLimitExceeded ? ERROR_INSUFFICIENT_BUFFER : ERROR_NO_UNICODE_TRANSLATION;
            return false;
        }
    } // namespace

    /// @brief Converts strict UTF-8 to UTF-16 while returning the native conversion code.
    bool utf8ToUtf16(std::string_view text, std::wstring &output, DWORD &nativeCode)
    {
        output.clear();
        nativeCode = ERROR_SUCCESS;

        if(text.empty())
        {
            return true;
        }

        // U+0000 is valid Unicode, but every native caller of this bridge passes the result to
        // NUL-terminated Win32 text APIs and therefore cannot preserve an embedded NUL.
        if(text.contains('\0'))
        {
            nativeCode = ERROR_INVALID_PARAMETER;
            return false;
        }
        return applyConversionOutcome(GameWIP::Win32Support::utf8ToWide(text, output), nativeCode);
    }

    /// @brief Converts UTF-16 to strict UTF-8 while returning the native conversion code.
    bool utf16ToUtf8(std::wstring_view text, std::string &output, DWORD &nativeCode)
    {
        output.clear();
        nativeCode = ERROR_SUCCESS;

        if(text.empty())
        {
            return true;
        }
        return applyConversionOutcome(GameWIP::Win32Support::wideToUtf8(text, output), nativeCode);
    }
} // namespace GameWIP::Desktop::Platform
