/// @file strings.cpp
/// @brief Allocation-aware Unicode string conversion.

#include "unicode/strings.h"
#include "unicode/unicode.h"

#include <new>
#include <span>
#include <stdexcept>

namespace GameWIP::Unicode
{
    namespace
    {
        using Types::StringConversionOutcome;

        [[nodiscard]] StringConversionOutcome measurementFailure(Types::MeasureOutcome outcome) noexcept
        {
            switch(outcome)
            {
            case Types::MeasureOutcome::Incomplete:
                return StringConversionOutcome::Incomplete;
            case Types::MeasureOutcome::InvalidEncoding:
                return StringConversionOutcome::InvalidEncoding;
            case Types::MeasureOutcome::SizeLimitExceeded:
                return StringConversionOutcome::SizeLimitExceeded;
            case Types::MeasureOutcome::Measured:
                return StringConversionOutcome::ConversionFailed;
            }
            return StringConversionOutcome::ConversionFailed;
        }
    } // namespace

    namespace Utf8
    {
        Types::StringConversionOutcome toUtf16String(std::string_view source, std::u16string &destination) noexcept
        {
            // Validate and measure the complete input before allocating output.
            const auto measured = measureToUtf16(source);
            if(measured.outcome != Types::MeasureOutcome::Measured)
            {
                return measurementFailure(measured.outcome);
            }

            try
            {
                // Convert into temporary storage so failures leave the destination intact.
                std::u16string converted(measured.requiredCodeUnits, u'\0');
                const auto result = convertToUtf16(source, converted);
                if(result.outcome != Types::ConversionOutcome::Converted || result.sourceBytesConsumed != source.size() ||
                   result.codeUnitsWritten != converted.size())
                {
                    return Types::StringConversionOutcome::ConversionFailed;
                }
                destination.swap(converted);
                return Types::StringConversionOutcome::Converted;
            }
            catch(const std::bad_alloc &)
            {
                return Types::StringConversionOutcome::OutOfMemory;
            }
            catch(const std::length_error &)
            {
                return Types::StringConversionOutcome::SizeLimitExceeded;
            }
        }
    } // namespace Utf8

    namespace Utf16
    {
        Types::StringConversionOutcome toUtf8String(std::u16string_view source, std::string &destination) noexcept
        {
            // Validate and measure the complete input before allocating output.
            const std::span<const char16_t> units(source.data(), source.size());
            const auto measured = measureToUtf8(units);
            if(measured.outcome != Types::MeasureOutcome::Measured)
            {
                return measurementFailure(measured.outcome);
            }

            try
            {
                // Convert into temporary storage so failures leave the destination intact.
                std::string converted(measured.requiredBytes, '\0');
                const auto result = convertToUtf8(units, converted);
                if(result.outcome != Types::ConversionOutcome::Converted || result.sourceCodeUnitsConsumed != source.size() ||
                   result.bytesWritten != converted.size())
                {
                    return Types::StringConversionOutcome::ConversionFailed;
                }
                destination.swap(converted);
                return Types::StringConversionOutcome::Converted;
            }
            catch(const std::bad_alloc &)
            {
                return Types::StringConversionOutcome::OutOfMemory;
            }
            catch(const std::length_error &)
            {
                return Types::StringConversionOutcome::SizeLimitExceeded;
            }
        }
    } // namespace Utf16
} // namespace GameWIP::Unicode
