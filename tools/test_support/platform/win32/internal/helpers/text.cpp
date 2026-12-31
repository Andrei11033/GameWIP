/// @file text.cpp
/// @brief UTF-8 and UTF-16 conversion for the TestSupport Win32 backend.

#include "test_support/platform/win32/internal/text.h"

#include "win32_support/unicode.h"

#include <new>
#include <stdexcept>
#include <string>
#include <string_view>

namespace GameWIP::TestSupport::Internal::Win32
{
    /// ------------------------------------------------------------
    /// UTF-8 to UTF-16 conversion
    /// ------------------------------------------------------------

    std::wstring utf8ToWide(std::string_view text)
    {
        if(text.contains('\0'))
        {
            throw std::invalid_argument("Win32 text contains an embedded null");
        }

        if(text.empty())
        {
            return {};
        }

        std::wstring output;
        const auto outcome = GameWIP::Win32Support::utf8ToWide(text, output);
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::OutOfMemory)
        {
            throw std::bad_alloc{};
        }
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::SizeLimitExceeded)
        {
            throw std::length_error("Win32 text exceeds the Unicode conversion limit");
        }
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::Incomplete ||
           outcome == GameWIP::Unicode::Types::StringConversionOutcome::InvalidEncoding)
        {
            throw std::invalid_argument("Win32 text is not valid UTF-8");
        }
        if(outcome != GameWIP::Unicode::Types::StringConversionOutcome::Converted)
        {
            throw std::runtime_error("Win32 UTF-8 conversion failed");
        }
        return output;
    }

    /// ------------------------------------------------------------
    /// UTF-16 to UTF-8 conversion
    /// ------------------------------------------------------------

    std::string wideToUtf8(std::wstring_view text)
    {
        if(text.empty())
        {
            return {};
        }

        std::string output;
        const auto outcome = GameWIP::Win32Support::wideToUtf8(text, output);
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::OutOfMemory)
        {
            throw std::bad_alloc{};
        }
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::SizeLimitExceeded)
        {
            throw std::length_error("Win32 text exceeds the Unicode conversion limit");
        }
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::Incomplete ||
           outcome == GameWIP::Unicode::Types::StringConversionOutcome::InvalidEncoding)
        {
            throw std::runtime_error("Win32 text is not valid UTF-16");
        }
        if(outcome != GameWIP::Unicode::Types::StringConversionOutcome::Converted)
        {
            throw std::runtime_error("Win32 UTF-16 conversion failed");
        }
        return output;
    }
} // namespace GameWIP::TestSupport::Internal::Win32
