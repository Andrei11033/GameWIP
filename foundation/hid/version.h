/// @file version.h
/// @brief Supported HID specification versions.
#pragma once

#include "hid/types.h"

namespace GameWIP::HID
{
    /// @brief Returns the independently pinned HID documents used by this library.
    [[nodiscard]] Types::StandardsVersion getStandardsVersion() noexcept;
} // namespace GameWIP::HID
