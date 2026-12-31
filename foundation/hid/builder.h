/// @file builder.h
/// @brief Canonical HID report descriptor generation.
#pragma once

#include "hid/types.h"
#include "status/result.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Descriptor definitions
    /// ------------------------------------------------------------

    /// @brief Definition for one collection and its local metadata.
    struct CollectionDefinition
    {
        // Local metadata
        std::span<const Types::UsageRange> usages{};           ///< Collection usages.
        std::span<const Types::LocalIndexRange> strings{};     ///< Collection string indexes.
        std::span<const Types::LocalIndexRange> designators{}; ///< Collection designator indexes.

        // Collection category
        Types::CollectionType type = Types::CollectionType::Physical; ///< Collection category.
    };

    /// @brief Definition for one generated report field group.
    struct FieldDefinition
    {
        // Local metadata
        std::span<const Types::UsageRange> usages{};           ///< Usages represented by the field.
        std::span<const Types::LocalIndexRange> strings{};     ///< String indexes associated with the field.
        std::span<const Types::LocalIndexRange> designators{}; ///< Designator indexes associated with the field.

        // Field behavior
        Types::FieldFlags flags{}; ///< Input, Output, or Feature flags.

        // Value ranges and units
        std::int32_t logicalMinimum = 0;  ///< Minimum logical value.
        std::int64_t logicalMaximum = 0;  ///< Maximum logical value.
        std::int32_t physicalMinimum = 0; ///< Minimum physical value.
        std::int64_t physicalMaximum = 0; ///< Maximum physical value.
        std::int32_t unitExponent = 0;    ///< Signed decimal unit exponent.
        std::uint32_t unit = 0;           ///< HID unit encoding.

        // Report layout
        std::uint32_t bitSize = 0;                               ///< Bits per value.
        std::uint32_t reportCount = 0;                           ///< Number of values in the field.
        std::uint8_t reportId = 0;                               ///< Report ID, or zero when IDs are not used.
        Types::ReportType reportType = Types::ReportType::Input; ///< Report direction and purpose.
    };

    /// ------------------------------------------------------------
    /// Descriptor builder
    /// ------------------------------------------------------------

    /// @brief Builds a canonical report descriptor from structured collections and fields.
    class DescriptorBuilder final
    {
    public:
        // Collection construction
        /// @brief Begins a collection using its local metadata.
        [[nodiscard]] GameWIP::Status::Types::Result<void> beginCollection(const CollectionDefinition &definition);

        /// @brief Begins a collection with one usage and no other local metadata.
        [[nodiscard]] GameWIP::Status::Types::Result<void> beginCollection(Types::Usage usage, Types::CollectionType type);

        // Field construction
        /// @brief Adds an Input, Output, or Feature field to the current collection.
        [[nodiscard]] GameWIP::Status::Types::Result<void> addField(const FieldDefinition &definition);

        // Descriptor finalization
        /// @brief Ends the most recently opened collection.
        [[nodiscard]] GameWIP::Status::Types::Result<void> endCollection() noexcept;

        /// @brief Emits a valid descriptor and consumes the builder state.
        [[nodiscard]] GameWIP::Status::Types::Result<std::vector<std::byte>> finish() && noexcept;

    private:
        // Descriptor item encoding
        [[nodiscard]] GameWIP::Status::Types::Status appendItem(
            std::uint8_t type,
            std::uint8_t tag,
            std::uint32_t value,
            std::uint8_t dataLength = 0xFFU);
        [[nodiscard]] GameWIP::Status::Types::Status appendLocalItems(
            std::span<const Types::UsageRange> usages,
            std::span<const Types::LocalIndexRange> strings,
            std::span<const Types::LocalIndexRange> designators);
        [[nodiscard]] GameWIP::Status::Types::Status appendUsage(Types::Usage usage);

        // Builder state
        std::vector<std::byte> bytes_{};
        std::size_t collectionDepth_ = 0;
        std::uint8_t reportIdMode_ = 0;
        bool failed_ = false;
    };
} // namespace GameWIP::HID
