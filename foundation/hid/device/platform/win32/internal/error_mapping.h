/// @file error_mapping.h
/// @brief Maps native Win32 HID errors to portable Status codes.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "status/status.h"

#include <cstdint>

#include <windows.h>

namespace GameWIP::HID::Platform::Win32::Internal
{
    /// @brief Maps one Win32 error to the portable HID failure category.
    [[nodiscard]] constexpr GameWIP::Status::Types::Code errorCode(std::uint32_t error, GameWIP::Status::Types::Code fallback) noexcept
    {
        using Code = GameWIP::Status::Types::Code;
        switch(error)
        {
        case ERROR_ACCESS_DENIED:
        case ERROR_PRIVILEGE_NOT_HELD:
            return Code::PermissionDenied;
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_DEVICE_NOT_CONNECTED:
            return Code::NotFound;
        case ERROR_OPERATION_ABORTED:
            return Code::Interrupted;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Code::OutOfMemory;
        default:
            return fallback;
        }
    }
} // namespace GameWIP::HID::Platform::Win32::Internal
