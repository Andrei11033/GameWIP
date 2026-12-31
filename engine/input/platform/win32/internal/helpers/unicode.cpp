/// @file unicode.cpp
/// @brief UTF-8 and Windows wide-string conversion helpers.

#include "input/platform/win32/internal/unicode.h"

#include "win32_support/unicode.h"

#include <new>
#include <string>
#include <string_view>

namespace GameWIP::Input::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Windows text conversion
    /// ------------------------------------------------------------

    [[nodiscard]] std::string wideToUtf8(std::wstring_view text)
    {
        std::string result;
        const auto outcome = GameWIP::Win32Support::wideToUtf8(text, result);
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::OutOfMemory)
        {
            throw std::bad_alloc{};
        }
        // Native metadata treats malformed text as an unavailable string.
        if(outcome != GameWIP::Unicode::Types::StringConversionOutcome::Converted)
        {
            return {};
        }
        return result;
    }

    [[nodiscard]] std::wstring utf8ToWide(std::string_view text)
    {
        std::wstring result;
        const auto outcome = GameWIP::Win32Support::utf8ToWide(text, result);
        if(outcome == GameWIP::Unicode::Types::StringConversionOutcome::OutOfMemory)
        {
            throw std::bad_alloc{};
        }
        if(outcome != GameWIP::Unicode::Types::StringConversionOutcome::Converted)
        {
            return {};
        }
        return result;
    }
} // namespace GameWIP::Input::Platform::Win32
