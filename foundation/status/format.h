/// @file format.h
/// @brief Optional human-readable formatting for operation statuses.
#pragma once

#include "status/result.h"

#include <format>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace GameWIP::Status
{
    /// @brief Formats a status code and any native code or diagnostic message.
    /// @return Human-readable text, not a machine-readable serialization, or OutOfMemory, SizeLimitExceeded, or Unknown on failure.
    [[nodiscard]] inline Types::Result<std::string> formatStatus(const Types::Status &status) noexcept
    {
        try
        {
            std::string formatted(Types::codeName(status.code()));
            const Types::Diagnostic *diagnostic = status.diagnostic();
            if(diagnostic != nullptr)
            {
                if(diagnostic->nativeCode)
                {
                    formatted += std::format(
                        " (nativeCode={}:{})",
                        Types::nativeCodeDomainName(diagnostic->nativeCode->domain),
                        diagnostic->nativeCode->value);
                }
                if(!diagnostic->message.empty())
                {
                    formatted += std::format(" ({})", diagnostic->message);
                }
            }
            return Types::Result<std::string>::success(std::move(formatted));
        }
        catch(const std::bad_alloc &)
        {
            return Types::Result<std::string>::failure(Types::Status(Types::Code::OutOfMemory));
        }
        catch(const std::length_error &)
        {
            return Types::Result<std::string>::failure(Types::Status(Types::Code::SizeLimitExceeded));
        }
        catch(const std::format_error &)
        {
            return Types::Result<std::string>::failure(Types::Status(Types::Code::Unknown));
        }
    }
} // namespace GameWIP::Status
