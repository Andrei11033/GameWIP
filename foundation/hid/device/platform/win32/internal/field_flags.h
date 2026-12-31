/// @file field_flags.h
/// @brief Win32 HID capability overrides for portable Main-item flags.
#pragma once

#include "hid/descriptor.h"

#include <cstdint>

namespace GameWIP::HID::Platform::Win32::Internal
{
    [[nodiscard]] constexpr Types::FieldFlags buttonFieldFlags(std::uint32_t bits) noexcept
    {
        Types::FieldFlags flags = decodeFieldFlags(bits);
        flags.bufferedBytes = false;
        return flags;
    }

    [[nodiscard]] constexpr Types::FieldFlags valueFieldFlags(std::uint32_t bits, bool hasNull) noexcept
    {
        Types::FieldFlags flags = decodeFieldFlags(bits);
        flags.nullState = hasNull;
        return flags;
    }
} // namespace GameWIP::HID::Platform::Win32::Internal
