/// @file native_error.cpp
/// @brief Maps Win32 standard-library error categories to portable diagnostics.

#include "test_support/platform/backend.h"

#include <optional>
#include <system_error>

namespace GameWIP::TestSupport::Platform
{
    std::optional<GameWIP::Status::Types::NativeCode> nativeCodeForError(const std::error_code &error) noexcept
    {
        if(!error)
        {
            return std::nullopt;
        }

        using GameWIP::Status::Types::NativeCode;
        using GameWIP::Status::Types::NativeCodeDomain;

        NativeCodeDomain domain = NativeCodeDomain::Other;
        if(&error.category() == &std::system_category())
        {
            domain = NativeCodeDomain::Win32Error;
        }
        else if(&error.category() == &std::generic_category())
        {
            domain = NativeCodeDomain::Errno;
        }

        return NativeCode{domain, error.value()};
    }
} // namespace GameWIP::TestSupport::Platform
