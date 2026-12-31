/// @file unicode.h
/// @brief Windows wide-string bridge for strict Unicode conversion.

#pragma once

#include "unicode/strings.h"

#include <string>
#include <string_view>

namespace GameWIP::Win32Support
{
    /// @brief Converts strict UTF-8 to a Windows UTF-16 wide string.
    /// @param source Source text, including any embedded U+0000.
    /// @param destination Replaced only on success.
    /// @return Complete conversion or an explicit failure.
    [[nodiscard]] Unicode::Types::StringConversionOutcome utf8ToWide(std::string_view source, std::wstring &destination) noexcept;

    /// @brief Converts a Windows UTF-16 wide string to strict UTF-8.
    /// @param source Source text, including any embedded U+0000.
    /// @param destination Replaced only on success.
    /// @return Complete conversion or an explicit failure.
    [[nodiscard]] Unicode::Types::StringConversionOutcome wideToUtf8(std::wstring_view source, std::string &destination) noexcept;
} // namespace GameWIP::Win32Support
