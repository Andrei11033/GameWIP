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
