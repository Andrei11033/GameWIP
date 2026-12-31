/// @file strings.h
/// @brief Allocation-aware Unicode string conversion.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace GameWIP::Unicode
{
    namespace Types
    {
        /// @brief Outcome of a complete string conversion.
        enum class StringConversionOutcome : std::uint8_t
        {
            Converted,         ///< The complete input was converted.
            Incomplete,        ///< Input ends with an incomplete encoded scalar.
            InvalidEncoding,   ///< Input contains malformed encoding.
            SizeLimitExceeded, ///< The required output size cannot be represented.
            OutOfMemory,       ///< Output storage could not be allocated.
            ConversionFailed   ///< The measured conversion could not be completed.
        };
    } // namespace Types

    namespace Utf8
    {
        /// @brief Converts complete strict UTF-8 text to a UTF-16 string.
        /// @param source Source text, including any embedded U+0000.
        /// @param destination Replaced only on success.
        /// @return Complete conversion or an explicit failure.
        [[nodiscard]] Types::StringConversionOutcome toUtf16String(std::string_view source, std::u16string &destination) noexcept;
    } // namespace Utf8

    namespace Utf16
    {
        /// @brief Converts complete strict UTF-16 text to a UTF-8 string.
        /// @param source Source text, including any embedded U+0000.
        /// @param destination Replaced only on success.
        /// @return Complete conversion or an explicit failure.
        [[nodiscard]] Types::StringConversionOutcome toUtf8String(std::u16string_view source, std::string &destination) noexcept;
    } // namespace Utf16
} // namespace GameWIP::Unicode
