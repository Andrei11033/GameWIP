/// @file unicode.cpp
/// @brief Windows wide-string bridge for strict Unicode conversion.

#include "win32_support/unicode.h"

#include <new>
#include <stdexcept>

namespace GameWIP::Win32Support
{
    static_assert(sizeof(wchar_t) == sizeof(char16_t));

    Unicode::Types::StringConversionOutcome utf8ToWide(std::string_view source, std::wstring &destination) noexcept
    {
        // Convert through portable UTF-16 before copying into native wide storage.
        std::u16string units;
        const auto outcome = Unicode::Utf8::toUtf16String(source, units);
        if(outcome != Unicode::Types::StringConversionOutcome::Converted)
        {
            return outcome;
        }

        try
        {
            std::wstring converted(units.size(), L'\0');
            for(std::size_t index = 0; index < units.size(); ++index)
            {
                converted[index] = static_cast<wchar_t>(units[index]);
            }
            destination.swap(converted);
            return Unicode::Types::StringConversionOutcome::Converted;
        }
        catch(const std::bad_alloc &)
        {
            return Unicode::Types::StringConversionOutcome::OutOfMemory;
        }
        catch(const std::length_error &)
        {
            return Unicode::Types::StringConversionOutcome::SizeLimitExceeded;
        }
    }

    Unicode::Types::StringConversionOutcome wideToUtf8(std::wstring_view source, std::string &destination) noexcept
    {
        try
        {
            // Copy code units instead of aliasing distinct character types.
            std::u16string units(source.size(), u'\0');
            for(std::size_t index = 0; index < source.size(); ++index)
            {
                units[index] = static_cast<char16_t>(source[index]);
            }
            return Unicode::Utf16::toUtf8String(units, destination);
        }
        catch(const std::bad_alloc &)
        {
            return Unicode::Types::StringConversionOutcome::OutOfMemory;
        }
        catch(const std::length_error &)
        {
            return Unicode::Types::StringConversionOutcome::SizeLimitExceeded;
        }
    }
} // namespace GameWIP::Win32Support
