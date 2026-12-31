/// @file report_field.h
/// @brief Shared validation for fields accessed through HID reports.

#pragma once

#include "hid/types.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace GameWIP::HID::Internal
{
    /// @brief Checks whether a field belongs to a layout and fits its report payload.
    [[nodiscard]] inline bool fieldMatches(
        const Types::Descriptor &descriptor,
        const Types::ReportLayout &layout,
        std::span<const std::byte> payload,
        std::size_t fieldIndex) noexcept
    {
        // Check the field identity and its declared ranges.
        if(fieldIndex >= descriptor.fields.size())
        {
            return false;
        }

        const Types::Field &field = descriptor.fields[fieldIndex];
        if(field.reportIndex >= descriptor.reports.size() || &descriptor.reports[field.reportIndex] != &layout || field.reportType != layout.type ||
           field.reportId != layout.reportId || field.logicalMinimum > field.logicalMaximum || field.physicalMinimum > field.physicalMaximum)
        {
            return false;
        }

        // Native descriptors can identify fields without exposing their bit offsets.
        if(!field.bitOffsetKnown)
        {
            return true;
        }

        if(field.bitSize == 0 || field.reportCount == 0 || field.bitOffset > layout.bitLength)
        {
            return false;
        }

        const std::uint64_t fieldBits = static_cast<std::uint64_t>(field.bitSize) * field.reportCount;
        if(fieldBits > layout.bitLength - field.bitOffset)
        {
            return false;
        }

        const std::uint64_t payloadBits = static_cast<std::uint64_t>(payload.size()) * 8U;
        return field.bitOffset <= payloadBits && fieldBits <= payloadBits - field.bitOffset;
    }
} // namespace GameWIP::HID::Internal
