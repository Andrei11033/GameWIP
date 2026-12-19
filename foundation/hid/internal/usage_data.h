/// @file usage_data.h
/// @brief Private declarations for generated HID Usage Tables data.
#pragma once

#include "hid/types.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace GameWIP::HID::Internal
{
    struct UsagePageName
    {
        std::uint16_t page = 0;
        std::string_view name{};
    };

    struct UsageEntryName
    {
        std::uint16_t page = 0;
        std::uint16_t usage = 0;
        std::string_view name{};
    };

    struct UsageGeneratorName
    {
        std::uint16_t page = 0;
        std::uint16_t first = 0;
        std::uint16_t last = 0;
        std::string_view prefix{};
    };

    [[nodiscard]] std::span<const UsagePageName> usagePageNames() noexcept;
    [[nodiscard]] std::span<const UsageEntryName> usageNames() noexcept;
    [[nodiscard]] std::span<const UsageGeneratorName> usageGeneratorNames() noexcept;
    [[nodiscard]] Types::Version usageTablesVersion() noexcept;
} // namespace GameWIP::HID::Internal
