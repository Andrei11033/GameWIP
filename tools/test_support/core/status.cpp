/// @file status.cpp
/// @brief Shared status formatting for TestSupport reports.

#include "test_support/types.h"

#include "status/format.h"

#include <format>
#include <new>
#include <stdexcept>
#include <string>
#include <utility>

namespace GameWIP::TestSupport
{
    /// ------------------------------------------------------------
    /// Status formatting
    /// ------------------------------------------------------------

    std::string formatStatus(const Types::Status &status)
    {
        auto result = GameWIP::Status::formatStatus(status);
        if(result.ok())
        {
            return std::move(result).value();
        }
        // Preserve the existing throwing TestSupport formatting interface.
        if(result.status().code() == GameWIP::Status::Types::Code::OutOfMemory)
        {
            throw std::bad_alloc();
        }
        if(result.status().code() == GameWIP::Status::Types::Code::SizeLimitExceeded)
        {
            throw std::length_error("Status formatting exceeded the string size limit");
        }
        throw std::format_error("Status formatting failed");
    }
} // namespace GameWIP::TestSupport
