/// @file standards.cpp
/// @brief Reports the pinned HID standards supported by the library.

#include "hid/version.h"

#include "hid/internal/usage_data.h"

namespace GameWIP::HID
{
    Types::StandardsVersion getStandardsVersion() noexcept
    {
        return {
            .classDefinition = {.major = 1, .minor = 11},
            .usageTables = Internal::usageTablesVersion(),
        };
    }
} // namespace GameWIP::HID
