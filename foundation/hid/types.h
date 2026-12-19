/// @file types.h
/// @brief Passive types for portable HID report descriptions.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

/// @brief Platform-neutral HID report descriptor and value types.
namespace GameWIP::HID::Types
{
    /// ------------------------------------------------------------
    /// Standard versions
    /// ------------------------------------------------------------

    /// @brief Version of one upstream HID document.
    struct Version
    {
        std::uint16_t major = 0; ///< Major version.
        std::uint16_t minor = 0; ///< Minor version.

        friend constexpr bool operator==(Version, Version) noexcept = default;
    };

    /// @brief Independently versioned HID documents supported by the library.
    struct StandardsVersion
    {
        // Document versions
        Version classDefinition{}; ///< HID Class Definition used by the report parser.
        Version usageTables{};     ///< HID Usage Tables used by the usage-name data.
    };

    /// ------------------------------------------------------------
    /// Report and collection kinds
    /// ------------------------------------------------------------

    /// @brief HID report direction and purpose.
    enum class ReportType : std::uint8_t
    {
        Input,
        Output,
        Feature
    };

    /// @brief Source used to interpret a device's HID report definition.
    enum class DescriptorSource : std::uint8_t
    {
        ReportDescriptor,  ///< Parsed from raw HID report-descriptor bytes.
        NativeCapabilities ///< Produced from operating-system HID capabilities.
    };

    /// @brief HID collection category.
    enum class CollectionType : std::uint8_t
    {
        Physical = 0x00,
        Application = 0x01,
        Logical = 0x02,
        Report = 0x03,
        NamedArray = 0x04,
        UsageSwitch = 0x05,
        UsageModifier = 0x06
    };

    /// @brief Numeric HID usage identity.
    struct Usage
    {
        std::uint16_t page = 0; ///< Usage page.
        std::uint16_t id = 0;   ///< Usage identifier within the page.

        /// @brief Reports whether either part of the usage identity is nonzero.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return page != 0 || id != 0;
        }

        friend constexpr bool operator==(Usage, Usage) noexcept = default;
    };

    /// @brief Inclusive usage range associated with a report field.
    struct UsageRange
    {
        // Usage interval
        Usage first{}; ///< First usage in the range.
        Usage last{};  ///< Last usage in the range.

        // Alternative set
        std::uint8_t delimiterSet = 0; ///< Alternative usage set from a Delimiter item.
    };

    /// @brief Inclusive string or designator index range.
    struct LocalIndexRange
    {
        // Index interval
        std::uint32_t first = 0; ///< First index in the range.
        std::uint32_t last = 0;  ///< Last index in the range.

        // Alternative set
        std::uint8_t delimiterSet = 0; ///< Alternative usage set from a Delimiter item.
    };

    /// ------------------------------------------------------------
    /// Descriptor layout
    /// ------------------------------------------------------------

    /// @brief Parsed HID collection and its parent collection.
    struct Collection
    {
        // Parent collection
        std::uint32_t parent = UINT32_MAX; ///< Parent index, or UINT32_MAX for a top-level collection.

        // Local metadata
        std::uint32_t usageOffset = 0;      ///< First collection usage in Descriptor::usageRanges.
        std::uint32_t usageCount = 0;       ///< Number of collection usage ranges.
        std::uint32_t stringOffset = 0;     ///< First collection string range in Descriptor::stringRanges.
        std::uint32_t stringCount = 0;      ///< Number of collection string ranges.
        std::uint32_t designatorOffset = 0; ///< First collection designator range in Descriptor::designatorRanges.
        std::uint32_t designatorCount = 0;  ///< Number of collection designator ranges.

        // Collection identity
        Usage usage{};                                  ///< Collection usage.
        CollectionType type = CollectionType::Physical; ///< Collection category.
    };

    /// @brief Main-item flags shared by Input, Output, and Feature fields.
    struct FieldFlags
    {
        // Main-item behavior
        bool constant = false;         ///< Whether the field is padding or constant data.
        bool variable = false;         ///< Whether each report value has an independent usage.
        bool relative = false;         ///< Whether values are relative changes.
        bool wrap = false;             ///< Whether values wrap at the logical range.
        bool nonLinear = false;        ///< Whether the logical range is nonlinear.
        bool noPreferredState = false; ///< Whether the field has no preferred state.
        bool nullState = false;        ///< Whether the field can report a null value.
        bool volatileValue = false;    ///< Whether the field may change independently of its control.
        bool bufferedBytes = false;    ///< Whether the field is a byte buffer rather than scalar values.
    };

    /// @brief One descriptor-defined field group in a HID report.
    struct Field
    {
        // Owning layout entries
        std::uint32_t reportIndex = UINT32_MAX; ///< Owning report layout index.
        std::uint32_t collection = UINT32_MAX;  ///< Owning collection index, or UINT32_MAX when outside a collection.

        // Local metadata
        std::uint32_t usageOffset = 0;      ///< First usage range in Descriptor::usageRanges.
        std::uint32_t usageCount = 0;       ///< Number of usage ranges.
        std::uint32_t stringOffset = 0;     ///< First string range in Descriptor::stringRanges.
        std::uint32_t stringCount = 0;      ///< Number of string ranges.
        std::uint32_t designatorOffset = 0; ///< First designator range in Descriptor::designatorRanges.
        std::uint32_t designatorCount = 0;  ///< Number of designator ranges.

        // Report value layout
        std::uint64_t bitOffset = 0;   ///< First bit in this report, excluding any report ID prefix.
        bool bitOffsetKnown = true;    ///< Whether the source exposes the field's report bit offset.
        std::uint32_t bitSize = 0;     ///< Bits per value, or zero when the source does not expose it.
        std::uint32_t reportCount = 0; ///< Number of values, or zero when the source does not expose it.

        // Logical and physical values
        std::int32_t logicalMinimum = 0;  ///< Minimum logical value.
        std::int64_t logicalMaximum = 0;  ///< Maximum logical value.
        std::int32_t physicalMinimum = 0; ///< Minimum physical value.
        std::int64_t physicalMaximum = 0; ///< Maximum physical value.
        std::int32_t unitExponent = 0;    ///< Signed decimal unit exponent.
        std::uint32_t unit = 0;           ///< HID unit encoding.

        // Report interpretation
        std::uint8_t reportId = 0;                 ///< Report ID, or zero when IDs are not used.
        ReportType reportType = ReportType::Input; ///< Report containing this field.
        bool button = false;                       ///< Whether the field uses usages from the HID Button page.
        FieldFlags flags{};                        ///< Main-item data and state flags.
        std::uint32_t rawFlags = 0;                ///< Complete Main-item flag value.
    };

    /// @brief Bit and byte lengths for one report ID and report type.
    struct ReportLayout
    {
        // Fields in the report
        std::uint32_t fieldIndexOffset = 0; ///< First index in Descriptor::reportFieldIndices.
        std::uint32_t fieldCount = 0;       ///< Number of fields in this report.

        // Report layout
        std::uint64_t bitLength = 0;         ///< Payload size, excluding any report ID prefix.
        std::uint8_t reportId = 0;           ///< Report ID, or zero when IDs are not used.
        ReportType type = ReportType::Input; ///< Report direction and purpose.
        bool bitLengthKnown = true;          ///< Whether the source provides this report's exact length.

        /// @brief Returns the payload size rounded up to whole bytes.
        [[nodiscard]] constexpr std::size_t byteLength() const noexcept
        {
            return static_cast<std::size_t>(bitLength / 8U + (bitLength % 8U != 0 ? 1U : 0U));
        }
    };

    /// @brief Numeric representation of one decoded Input value.
    enum class InputValueKind : std::uint8_t
    {
        Boolean,        ///< A one-bit logical state encoded as zero or one.
        Null,           ///< A null state outside the field's logical range.
        SignedInteger,  ///< A signed logical value stored in two's-complement form.
        UnsignedInteger ///< An unsigned logical value.
    };

    /// @brief One scalar decoded from an Input report.
    struct DecodedInputValue
    {
        // Descriptor identity
        std::uint32_t fieldIndex = 0; ///< Field index in the parsed descriptor.
        std::uint32_t valueIndex = 0; ///< Zero-based value within the field.

        // Logical value
        std::uint64_t rawValue = 0;                            ///< Unsigned value or two's-complement signed bits.
        InputValueKind kind = InputValueKind::UnsignedInteger; ///< Interpretation of rawValue.
    };

    /// @brief Opaque descriptor item retained for inspection.
    struct OpaqueItem
    {
        // Source location
        std::uint32_t byteOffset = 0; ///< Offset of the item in the source descriptor.

        // Retained item data
        std::uint32_t byteOffsetInData = 0; ///< Offset of its complete bytes in Descriptor::opaqueData.
        std::uint16_t byteCount = 0;        ///< Number of complete item bytes retained.
        std::uint8_t type = 0;              ///< Raw item type bits.
        std::uint8_t tag = 0;               ///< Raw item tag.
        bool longItem = false;              ///< Whether this is a long-item encoding.
    };

    /// @brief Owned semantic model for one HID report descriptor.
    struct Descriptor
    {
        // Descriptor source
        DescriptorSource source = DescriptorSource::ReportDescriptor; ///< Origin of this parsed field model.

        // Parsed layout
        std::vector<Collection> collections{};           ///< Collections in descriptor order.
        std::vector<Field> fields{};                     ///< Report fields in descriptor order.
        std::vector<ReportLayout> reports{};             ///< Layouts in first-seen order.
        std::vector<std::uint32_t> reportFieldIndices{}; ///< Field indexes grouped by report layout.

        // Local metadata
        std::vector<UsageRange> usageRanges{};           ///< Usage ranges referenced by fields.
        std::vector<LocalIndexRange> stringRanges{};     ///< String index ranges referenced by fields.
        std::vector<LocalIndexRange> designatorRanges{}; ///< Designator ranges referenced by fields.

        // Opaque descriptor data
        std::vector<OpaqueItem> opaqueItems{}; ///< Unknown or reserved items retained for inspection.
        std::vector<std::byte> opaqueData{};   ///< Raw bytes for opaqueItems.

        // Parse state
        bool usesReportIds = false; ///< Whether report data begins with a Report ID byte.
        bool complete = true;       ///< Whether every descriptor item was interpreted.
    };

    /// @brief Resource bounds applied while parsing device-provided descriptors.
    struct ParseLimits
    {
        // Descriptor and layout limits
        std::size_t maximumDescriptorBytes = 65536; ///< Maximum source descriptor size.
        std::size_t maximumFields = 8192;           ///< Maximum parsed report fields.
        std::size_t maximumLocalRanges = 32768;     ///< Maximum retained usage, string, and designator ranges.
        std::size_t maximumCollections = 4096;      ///< Maximum nested collections.

        // Per-report and parser-state limits
        std::size_t maximumReportBytes = 65536;   ///< Maximum payload size for one report.
        std::size_t maximumGlobalStackDepth = 64; ///< Maximum Global Push depth.
    };
} // namespace GameWIP::HID::Types
