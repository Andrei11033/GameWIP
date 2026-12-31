/// @file descriptor.h
/// @brief HID report descriptor parsing and layout lookup.
#pragma once

#include "hid/types.h"
#include "status/result.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Main-item flag conversion
    /// ------------------------------------------------------------

    /// @brief Decodes the defined HID Main-item flag bits.
    /// @param bits Raw Main-item flags; reserved higher bits are ignored.
    [[nodiscard]] constexpr Types::FieldFlags decodeFieldFlags(std::uint32_t bits) noexcept
    {
        return {
            (bits & 0x001U) != 0,
            (bits & 0x002U) != 0,
            (bits & 0x004U) != 0,
            (bits & 0x008U) != 0,
            (bits & 0x010U) != 0,
            (bits & 0x020U) != 0,
            (bits & 0x040U) != 0,
            (bits & 0x080U) != 0,
            (bits & 0x100U) != 0,
        };
    }

    /// @brief Encodes the defined HID Main-item flag bits without reserved bits.
    [[nodiscard]] constexpr std::uint32_t encodeFieldFlags(Types::FieldFlags flags) noexcept
    {
        return (flags.constant ? 0x001U : 0U) | (flags.variable ? 0x002U : 0U) | (flags.relative ? 0x004U : 0U) | (flags.wrap ? 0x008U : 0U) |
               (flags.nonLinear ? 0x010U : 0U) | (flags.noPreferredState ? 0x020U : 0U) | (flags.nullState ? 0x040U : 0U) |
               (flags.volatileValue ? 0x080U : 0U) | (flags.bufferedBytes ? 0x100U : 0U);
    }

    /// ------------------------------------------------------------
    /// Descriptor parsing
    /// ------------------------------------------------------------

    /// @brief Parses a HID 1.11 report descriptor into a reusable field layout.
    /// @param bytes Raw report descriptor bytes.
    /// @param limits Resource bounds for untrusted descriptor data.
    /// @return Parsed descriptor or the precise operation status.
    [[nodiscard]] GameWIP::Status::Types::Result<Types::Descriptor> parseReportDescriptor(
        std::span<const std::byte> bytes,
        Types::ParseLimits limits = {}) noexcept;

    /// ------------------------------------------------------------
    /// Descriptor lookup
    /// ------------------------------------------------------------

    /// @brief Finds a report layout by type and report ID.
    [[nodiscard]] const Types::ReportLayout *findReport(const Types::Descriptor &descriptor, Types::ReportType type, std::uint8_t reportId) noexcept;

    /// @brief Returns the declared usage range containing one value's usage index.
    [[nodiscard]] const Types::UsageRange *usageRange(
        const Types::Descriptor &descriptor,
        const Types::Field &field,
        std::size_t usageIndex) noexcept;

    /// @brief Resolves the primary usage assigned to a per-usage field value.
    /// @details Variable fields repeat their final declared usage for surplus values. Array selectors do not map to usages by value index.
    [[nodiscard]] std::optional<Types::Usage> usageAt(
        const Types::Descriptor &descriptor,
        const Types::Field &field,
        std::size_t usageIndex) noexcept;
} // namespace GameWIP::HID
