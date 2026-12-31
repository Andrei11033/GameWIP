/// @file line_ending.h
/// @brief Shared validation and resolution of Terminal output line endings.

#pragma once

#include "terminal/output_types.h"
#include "terminal/platform/backend.h"

#include <string_view>

namespace GameWIP::Terminal::Internal
{
    /// @brief Checks whether the public line-ending value is supported.
    [[nodiscard]] inline bool validLineEnding(Types::Output::LineEnding lineEnding) noexcept
    {
        switch(lineEnding)
        {
        case Types::Output::LineEnding::Native:
        case Types::Output::LineEnding::Lf:
        case Types::Output::LineEnding::CrLf:
            return true;
        }

        return false;
    }

    /// @brief Resolves a validated line-ending policy to emitted bytes.
    [[nodiscard]] inline std::string_view lineEndingText(Types::Output::LineEnding lineEnding) noexcept
    {
        switch(lineEnding)
        {
        case Types::Output::LineEnding::Native:
            return Platform::nativeLineEnding();
        case Types::Output::LineEnding::Lf:
            return "\n";
        case Types::Output::LineEnding::CrLf:
            return "\r\n";
        }

        return {};
    }
} // namespace GameWIP::Terminal::Internal
