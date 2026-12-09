/// @file status.cpp
/// @brief Shared private infrastructure-status helpers for TestSupport.

#include "test_support/internal/status.h"
#include "test_support/platform/backend.h"

#include <optional>
#include <system_error>

namespace GameWIP::TestSupport::Internal
{
    /// ------------------------------------------------------------
    /// Infrastructure status construction
    /// ------------------------------------------------------------

    using GameWIP::Status::Types::Code;
    using GameWIP::Status::Types::NativeCode;
    using GameWIP::Status::Types::NativeCodeDomain;
    using GameWIP::Status::Types::Status;

    Status failureStatus(Code code, std::optional<NativeCode> nativeCode) noexcept
    {
        return nativeCode.has_value() ? Status::withDiagnostic(code, *nativeCode) : Status(code);
    }

    std::optional<NativeCode> nativeCode(const std::error_code &error) noexcept
    {
        return Platform::nativeCodeForError(error);
    }

    std::optional<NativeCode> errnoCode(int value) noexcept
    {
        return value == 0 ? std::nullopt : std::optional<NativeCode>(NativeCode{NativeCodeDomain::Errno, value});
    }
} // namespace GameWIP::TestSupport::Internal
