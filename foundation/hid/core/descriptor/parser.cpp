/// @file parser.cpp
/// @brief Parses HID report descriptors into checked field layouts.

#include "hid/descriptor.h"

#include <bit>
#include <limits>
#include <new>
#include <optional>
#include <string_view>
#include <vector>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Descriptor parser state and helpers
    /// ------------------------------------------------------------

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using DescriptorResult = GameWIP::Status::Types::Result<Types::Descriptor>;

        struct GlobalState
        {
            // Usage interpretation
            std::uint16_t usagePage = 0;

            // Logical and physical values
            std::int32_t logicalMinimum = 0;
            std::int64_t logicalMaximum = 0;
            std::int32_t physicalMinimum = 0;
            std::int64_t physicalMaximum = 0;
            std::int32_t unitExponent = 0;
            std::uint32_t unit = 0;

            // Report layout
            std::uint32_t reportSize = 0;
            std::uint32_t reportCount = 0;
            std::uint8_t reportId = 0;
        };

        struct LocalState
        {
            // Local metadata
            std::vector<Types::UsageRange> usages{};
            std::vector<Types::LocalIndexRange> strings{};
            std::vector<Types::LocalIndexRange> designators{};

            // Pending range starts
            std::optional<std::size_t> usageMinimum{};
            std::optional<std::size_t> stringMinimum{};
            std::optional<std::size_t> designatorMinimum{};

            // Delimiter state
            std::uint8_t delimiterSet = 0;
            std::uint8_t nextDelimiterSet = 1;

            void clear() noexcept
            {
                usages.clear();
                strings.clear();
                designators.clear();

                usageMinimum.reset();
                stringMinimum.reset();
                designatorMinimum.reset();

                delimiterSet = 0;
                nextDelimiterSet = 1;
            }
        };

        struct PendingReport
        {
            // Report layout
            Types::ReportLayout layout{};

            // Fields in descriptor order
            std::vector<std::uint32_t> fieldIndices{};
        };

        [[nodiscard]] std::uint32_t unsignedValue(std::span<const std::byte> bytes, std::size_t offset, std::size_t count) noexcept
        {
            std::uint32_t value = 0;
            for(std::size_t index = 0; index < count; ++index)
            {
                value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[offset + index])) << (index * 8U);
            }
            return value;
        }

        [[nodiscard]] std::int32_t signedValue(std::uint32_t value, std::size_t size) noexcept
        {
            if(size == sizeof(value))
            {
                return std::bit_cast<std::int32_t>(value);
            }
            if(size == 0)
            {
                return static_cast<std::int32_t>(value);
            }

            const std::uint32_t signBit = std::uint32_t{1} << (size * 8U - 1U);
            if((value & signBit) == 0)
            {
                return static_cast<std::int32_t>(value);
            }

            const std::uint32_t mask = (std::uint32_t{1} << (size * 8U)) - 1U;
            return static_cast<std::int32_t>(value | ~mask);
        }

        [[nodiscard]] Types::Usage decodeUsage(std::uint32_t value, std::size_t size, std::uint16_t page) noexcept
        {
            if(size == 4)
            {
                return {static_cast<std::uint16_t>(value >> 16U), static_cast<std::uint16_t>(value)};
            }
            return {page, static_cast<std::uint16_t>(value)};
        }

        [[nodiscard]] DescriptorResult failure(Code code, std::string_view message = {}) noexcept
        {
            return DescriptorResult::failure(Status::withDiagnostic(code, message));
        }

        [[nodiscard]] bool appendOpaque(
            Types::Descriptor &descriptor,
            std::span<const std::byte> source,
            std::size_t offset,
            std::size_t count,
            std::uint8_t type,
            std::uint8_t tag,
            bool longItem = false)
        {
            if(offset > std::numeric_limits<std::uint32_t>::max() || descriptor.opaqueData.size() > std::numeric_limits<std::uint32_t>::max() ||
               count > std::numeric_limits<std::uint16_t>::max())
            {
                return false;
            }

            Types::OpaqueItem item{};
            item.byteOffset = static_cast<std::uint32_t>(offset);
            item.byteOffsetInData = static_cast<std::uint32_t>(descriptor.opaqueData.size());
            item.byteCount = static_cast<std::uint16_t>(count);
            item.type = type;
            item.tag = tag;
            item.longItem = longItem;
            descriptor.opaqueItems.push_back(item);
            descriptor.opaqueData.insert(
                descriptor.opaqueData.end(),
                source.begin() + static_cast<std::ptrdiff_t>(offset),
                source.begin() + static_cast<std::ptrdiff_t>(offset + count));
            descriptor.complete = false;
            return true;
        }

        [[nodiscard]] std::size_t findPendingReport(const std::vector<PendingReport> &reports, Types::ReportType type, std::uint8_t reportId) noexcept
        {
            for(std::size_t index = 0; index < reports.size(); ++index)
            {
                if(reports[index].layout.type == type && reports[index].layout.reportId == reportId)
                {
                    return index;
                }
            }
            return reports.size();
        }

        [[nodiscard]] bool localRangesFit(const Types::Descriptor &descriptor, const LocalState &local, const Types::ParseLimits &limits) noexcept
        {
            constexpr std::size_t maximumCount = std::numeric_limits<std::uint32_t>::max();
            const auto addRangeCount = [](std::size_t &total, std::size_t count) noexcept
            {
                if(count > maximumCount - total)
                {
                    return false;
                }
                total += count;
                return true;
            };

            std::size_t retainedCount = 0;
            if(!addRangeCount(retainedCount, descriptor.usageRanges.size()) || !addRangeCount(retainedCount, descriptor.stringRanges.size()) ||
               !addRangeCount(retainedCount, descriptor.designatorRanges.size()))
            {
                return false;
            }

            std::size_t pendingCount = 0;
            if(!addRangeCount(pendingCount, local.usages.size()) || !addRangeCount(pendingCount, local.strings.size()) ||
               !addRangeCount(pendingCount, local.designators.size()))
            {
                return false;
            }

            return retainedCount <= limits.maximumLocalRanges && pendingCount <= limits.maximumLocalRanges - retainedCount;
        }

        [[nodiscard]] bool validItemDataLength(std::uint8_t type, std::uint8_t tag, std::size_t size) noexcept
        {
            if(type == 0)
            {
                if(tag == 10)
                {
                    return size == 1;
                }
                if(tag == 12)
                {
                    return size == 0;
                }
                return tag == 8 || tag == 9 || tag == 11 ? size == 1 || size == 2 || size == 4 : true;
            }
            if(type == 1)
            {
                if(tag == 10 || tag == 11)
                {
                    return size == 0;
                }
                if(tag == 5 || tag == 8)
                {
                    return size == 1;
                }
                if(tag <= 9)
                {
                    return size == 1 || size == 2 || size == 4;
                }
                return true;
            }
            if(type == 2)
            {
                if(tag == 10)
                {
                    return size == 1;
                }
                return tag <= 9 ? size == 1 || size == 2 || size == 4 : true;
            }
            return true;
        }

        [[nodiscard]] bool appendIndexRange(
            std::vector<Types::LocalIndexRange> &ranges,
            std::optional<std::size_t> &minimum,
            std::uint32_t value,
            bool isMinimum,
            std::uint8_t delimiterSet)
        {
            if(isMinimum)
            {
                if(minimum.has_value())
                {
                    return false;
                }
                ranges.push_back({value, value, delimiterSet});
                minimum = ranges.size() - 1;
                return true;
            }

            if(!minimum.has_value())
            {
                return false;
            }
            Types::LocalIndexRange &range = ranges[*minimum];
            if(value < range.first || range.delimiterSet != delimiterSet)
            {
                return false;
            }
            range.last = value;
            minimum.reset();
            return true;
        }

        [[nodiscard]] bool appendUsageRange(LocalState &local, Types::Usage usage, bool isMinimum)
        {
            if(isMinimum)
            {
                if(local.usageMinimum.has_value())
                {
                    return false;
                }
                local.usages.push_back({usage, usage, local.delimiterSet});
                local.usageMinimum = local.usages.size() - 1;
                return true;
            }

            if(!local.usageMinimum.has_value())
            {
                return false;
            }
            Types::UsageRange &range = local.usages[*local.usageMinimum];
            if(usage.page != range.first.page || usage.id < range.first.id || range.delimiterSet != local.delimiterSet)
            {
                return false;
            }
            range.last = usage;
            local.usageMinimum.reset();
            return true;
        }

        [[nodiscard]] bool appendField(
            Types::Descriptor &descriptor,
            LocalState &local,
            const GlobalState &global,
            std::uint32_t collection,
            Types::ReportType type,
            std::uint32_t flags,
            std::vector<PendingReport> &reports,
            const Types::ParseLimits &limits)
        {
            // Validate local items and field dimensions.
            if(global.reportSize == 0 || global.reportCount == 0 || global.logicalMinimum > global.logicalMaximum ||
               global.physicalMinimum > global.physicalMaximum || local.usageMinimum.has_value() || local.stringMinimum.has_value() ||
               local.designatorMinimum.has_value() || local.delimiterSet != 0 || !localRangesFit(descriptor, local, limits))
            {
                return false;
            }

            if(descriptor.fields.size() >= limits.maximumFields || descriptor.fields.size() >= std::numeric_limits<std::uint32_t>::max())
            {
                return false;
            }

            // Resolve the report and check its next payload size.
            const std::size_t reportIndex = findPendingReport(reports, type, global.reportId);
            if(reportIndex == reports.size())
            {
                PendingReport report{};
                report.layout.type = type;
                report.layout.reportId = global.reportId;
                reports.push_back(std::move(report));
            }

            const std::size_t resolvedReportIndex = reportIndex == reports.size() ? reports.size() - 1 : reportIndex;
            PendingReport &report = reports[resolvedReportIndex];
            const std::uint64_t fieldBits = static_cast<std::uint64_t>(global.reportSize) * global.reportCount;
            if(fieldBits > std::numeric_limits<std::uint64_t>::max() - report.layout.bitLength)
            {
                return false;
            }
            const std::uint64_t nextBitLength = report.layout.bitLength + fieldBits;
            const std::uint64_t nextByteLength = nextBitLength / 8U + (nextBitLength % 8U != 0 ? 1U : 0U);
            if(nextByteLength > limits.maximumReportBytes)
            {
                return false;
            }

            // Append the field and its local metadata.
            Types::Field field{};
            field.reportIndex = static_cast<std::uint32_t>(resolvedReportIndex);
            field.collection = collection;
            field.usageOffset = static_cast<std::uint32_t>(descriptor.usageRanges.size());
            field.usageCount = static_cast<std::uint32_t>(local.usages.size());
            field.stringOffset = static_cast<std::uint32_t>(descriptor.stringRanges.size());
            field.stringCount = static_cast<std::uint32_t>(local.strings.size());
            field.designatorOffset = static_cast<std::uint32_t>(descriptor.designatorRanges.size());
            field.designatorCount = static_cast<std::uint32_t>(local.designators.size());
            field.bitOffset = report.layout.bitLength;
            field.bitSize = global.reportSize;
            field.reportCount = global.reportCount;
            field.logicalMinimum = global.logicalMinimum;
            field.logicalMaximum = global.logicalMaximum;
            field.physicalMinimum = global.physicalMinimum;
            field.physicalMaximum = global.physicalMaximum;
            field.unitExponent = global.unitExponent;
            field.unit = global.unit;
            field.reportId = global.reportId;
            field.reportType = type;
            field.button = type == Types::ReportType::Input && !local.usages.empty();
            for(const Types::UsageRange &usage : local.usages)
            {
                field.button = field.button && usage.first.page == 0x09 && usage.last.page == 0x09;
            }
            field.rawFlags = flags;
            field.flags = {
                (flags & 0x01U) != 0,
                (flags & 0x02U) != 0,
                (flags & 0x04U) != 0,
                (flags & 0x08U) != 0,
                (flags & 0x10U) != 0,
                (flags & 0x20U) != 0,
                (flags & 0x40U) != 0,
                (flags & 0x80U) != 0,
                (flags & 0x100U) != 0};

            descriptor.usageRanges.insert(descriptor.usageRanges.end(), local.usages.begin(), local.usages.end());
            descriptor.stringRanges.insert(descriptor.stringRanges.end(), local.strings.begin(), local.strings.end());
            descriptor.designatorRanges.insert(descriptor.designatorRanges.end(), local.designators.begin(), local.designators.end());
            descriptor.fields.push_back(field);
            report.fieldIndices.push_back(static_cast<std::uint32_t>(descriptor.fields.size() - 1));
            report.layout.bitLength = nextBitLength;
            return true;
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Report descriptor parsing
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<Types::Descriptor> parseReportDescriptor(std::span<const std::byte> bytes, Types::ParseLimits limits) noexcept
    {
        if(bytes.empty())
        {
            return failure(Code::InvalidArgument, "The report descriptor is empty.");
        }
        if(bytes.size() > limits.maximumDescriptorBytes)
        {
            return failure(Code::SizeLimitExceeded, "The report descriptor exceeds the configured size limit.");
        }

        try
        {
            Types::Descriptor descriptor{};
            GlobalState global{};
            LocalState local{};
            std::vector<GlobalState> globalStack{};
            std::vector<std::uint32_t> collectionStack{};
            std::vector<PendingReport> reports{};
            bool sawNumberedReport = false;
            bool sawUnnumberedReport = false;

            std::size_t offset = 0;
            while(offset < bytes.size())
            {
                const std::size_t itemOffset = offset;
                const std::uint8_t prefix = std::to_integer<std::uint8_t>(bytes[offset++]);

                // Retain long items without assigning them semantics.
                if(prefix == 0xFEU)
                {
                    if(bytes.size() - offset < 2)
                    {
                        return failure(Code::InvalidData, "A long item header is truncated.");
                    }
                    const std::size_t dataLength = std::to_integer<std::uint8_t>(bytes[offset]);
                    const std::uint8_t tag = std::to_integer<std::uint8_t>(bytes[offset + 1]);
                    offset += 2;
                    if(dataLength > bytes.size() - offset)
                    {
                        return failure(Code::InvalidData, "A long item payload is truncated.");
                    }
                    if(!appendOpaque(descriptor, bytes, itemOffset, dataLength + 3, 3, tag, true))
                    {
                        return failure(Code::SizeLimitExceeded, "Opaque descriptor data exceeds the configured representation limits.");
                    }
                    offset += dataLength;
                    continue;
                }

                const std::uint32_t prefixBits = prefix;
                const std::size_t sizeCode = prefixBits & 0x03U;
                const std::size_t dataLength = sizeCode == 3 ? 4 : sizeCode;
                const std::uint8_t type = static_cast<std::uint8_t>((prefixBits >> 2U) & 0x03U);
                const std::uint8_t tag = static_cast<std::uint8_t>((prefixBits >> 4U) & 0x0FU);
                if(!validItemDataLength(type, tag, dataLength))
                {
                    return failure(Code::InvalidData, "A known HID item has an invalid data length.");
                }
                if(dataLength > bytes.size() - offset)
                {
                    return failure(Code::InvalidData, "A short item payload is truncated.");
                }
                const std::uint32_t value = unsignedValue(bytes, offset, dataLength);
                offset += dataLength;

                // Update global report state.
                if(type == 1)
                {
                    switch(tag)
                    {
                    case 0:
                        if(value > std::numeric_limits<std::uint16_t>::max())
                        {
                            return failure(Code::InvalidData, "The usage page exceeds the HID field width.");
                        }
                        global.usagePage = static_cast<std::uint16_t>(value);
                        break;
                    case 1:
                        global.logicalMinimum = signedValue(value, dataLength);
                        break;
                    case 2:
                        global.logicalMaximum = global.logicalMinimum < 0 ? signedValue(value, dataLength) : static_cast<std::int64_t>(value);
                        break;
                    case 3:
                        global.physicalMinimum = signedValue(value, dataLength);
                        break;
                    case 4:
                        global.physicalMaximum = global.physicalMinimum < 0 ? signedValue(value, dataLength) : static_cast<std::int64_t>(value);
                        break;
                    case 5:
                        global.unitExponent = static_cast<std::int32_t>(value & 0x0FU);
                        if(global.unitExponent >= 8)
                        {
                            global.unitExponent -= 16;
                        }
                        break;
                    case 6:
                        global.unit = value;
                        break;
                    case 7:
                        global.reportSize = value;
                        break;
                    case 8:
                        if(dataLength != 1 || value == 0 || value > std::numeric_limits<std::uint8_t>::max())
                        {
                            return failure(Code::InvalidData, "A report ID must be in the range 1 through 255.");
                        }
                        global.reportId = static_cast<std::uint8_t>(value);
                        break;
                    case 9:
                        global.reportCount = value;
                        break;
                    case 10:
                        if(globalStack.size() >= limits.maximumGlobalStackDepth)
                        {
                            return failure(Code::SizeLimitExceeded, "The Global item stack exceeds the configured depth limit.");
                        }
                        globalStack.push_back(global);
                        break;
                    case 11:
                        if(globalStack.empty())
                        {
                            return failure(Code::InvalidData, "A Global Pop item has no matching Push item.");
                        }
                        global = globalStack.back();
                        globalStack.pop_back();
                        break;
                    default:
                        if(!appendOpaque(descriptor, bytes, itemOffset, dataLength + 1, type, tag))
                        {
                            return failure(Code::SizeLimitExceeded, "Opaque descriptor data exceeds the configured representation limits.");
                        }
                        break;
                    }
                    if(!localRangesFit(descriptor, local, limits))
                    {
                        return failure(Code::SizeLimitExceeded, "Local descriptor ranges exceed the configured limit.");
                    }
                    continue;
                }

                // Collect local usages and labels for the next Main item.
                if(type == 2)
                {
                    const Types::Usage usage = decodeUsage(value, dataLength, global.usagePage);
                    switch(tag)
                    {
                    case 0:
                        if(local.usageMinimum.has_value())
                        {
                            return failure(Code::InvalidData, "A Usage item interrupted an unfinished Usage Minimum and Maximum pair.");
                        }
                        local.usages.push_back({usage, usage, local.delimiterSet});
                        break;
                    case 1:
                    case 2:
                        if(!appendUsageRange(local, usage, tag == 1))
                        {
                            return failure(Code::InvalidData, "A Usage Minimum and Maximum pair is invalid.");
                        }
                        break;
                    case 3:
                        if(local.designatorMinimum.has_value())
                        {
                            return failure(Code::InvalidData, "A Designator Index interrupted an unfinished Designator Minimum and Maximum pair.");
                        }
                        local.designators.push_back({value, value, local.delimiterSet});
                        break;
                    case 4:
                        if(!appendIndexRange(local.designators, local.designatorMinimum, value, true, local.delimiterSet))
                        {
                            return failure(Code::InvalidData, "A Designator Minimum is duplicated.");
                        }
                        break;
                    case 5:
                        if(!appendIndexRange(local.designators, local.designatorMinimum, value, false, local.delimiterSet))
                        {
                            return failure(Code::InvalidData, "A Designator Maximum has no valid minimum.");
                        }
                        break;
                    case 7:
                        if(local.stringMinimum.has_value())
                        {
                            return failure(Code::InvalidData, "A String Index interrupted an unfinished String Minimum and Maximum pair.");
                        }
                        local.strings.push_back({value, value, local.delimiterSet});
                        break;
                    case 8:
                        if(!appendIndexRange(local.strings, local.stringMinimum, value, true, local.delimiterSet))
                        {
                            return failure(Code::InvalidData, "A String Minimum is duplicated.");
                        }
                        break;
                    case 9:
                        if(!appendIndexRange(local.strings, local.stringMinimum, value, false, local.delimiterSet))
                        {
                            return failure(Code::InvalidData, "A String Maximum has no valid minimum.");
                        }
                        break;
                    case 10:
                        if(value == 1 && local.delimiterSet == 0)
                        {
                            if(local.nextDelimiterSet == 0)
                            {
                                return failure(Code::SizeLimitExceeded, "A field contains too many alternative usage sets.");
                            }
                            local.delimiterSet = local.nextDelimiterSet++;
                            break;
                        }
                        if(value == 0 && local.delimiterSet != 0)
                        {
                            local.delimiterSet = 0;
                            break;
                        }
                        return failure(Code::InvalidData, "A Delimiter item is invalid or nested.");
                    default:
                        if(!appendOpaque(descriptor, bytes, itemOffset, dataLength + 1, type, tag))
                        {
                            return failure(Code::SizeLimitExceeded, "Opaque descriptor data exceeds the configured representation limits.");
                        }
                        break;
                    }
                    if(!localRangesFit(descriptor, local, limits))
                    {
                        return failure(Code::SizeLimitExceeded, "Local descriptor ranges exceed the configured limit.");
                    }
                    continue;
                }

                // Build collections and report fields.
                if(type == 0)
                {
                    switch(tag)
                    {
                    case 8:
                    case 9:
                    case 11:
                    {
                        const Types::ReportType reportType =
                            tag == 8 ? Types::ReportType::Input : (tag == 9 ? Types::ReportType::Output : Types::ReportType::Feature);
                        if(global.reportId == 0)
                        {
                            sawUnnumberedReport = true;
                        }
                        else
                        {
                            sawNumberedReport = true;
                        }
                        if(!appendField(
                               descriptor,
                               local,
                               global,
                               collectionStack.empty() ? UINT32_MAX : collectionStack.back(),
                               reportType,
                               value,
                               reports,
                               limits))
                        {
                            return failure(Code::InvalidData, "A report field is invalid or exceeds a configured limit.");
                        }
                        if((value & ~0x1FFU) != 0)
                        {
                            descriptor.complete = false;
                        }
                        local.clear();
                        break;
                    }
                    case 10:
                    {
                        if(local.usageMinimum.has_value() || local.stringMinimum.has_value() || local.designatorMinimum.has_value() ||
                           local.delimiterSet != 0)
                        {
                            return failure(Code::InvalidData, "A Collection item follows an incomplete local item group.");
                        }
                        if(descriptor.collections.size() >= limits.maximumCollections || descriptor.collections.size() >= UINT32_MAX ||
                           !localRangesFit(descriptor, local, limits))
                        {
                            return failure(Code::SizeLimitExceeded, "The collection count exceeds the configured limit.");
                        }
                        Types::Collection collection{};
                        collection.parent = collectionStack.empty() ? UINT32_MAX : collectionStack.back();
                        collection.usageOffset = static_cast<std::uint32_t>(descriptor.usageRanges.size());
                        collection.usageCount = static_cast<std::uint32_t>(local.usages.size());
                        collection.stringOffset = static_cast<std::uint32_t>(descriptor.stringRanges.size());
                        collection.stringCount = static_cast<std::uint32_t>(local.strings.size());
                        collection.designatorOffset = static_cast<std::uint32_t>(descriptor.designatorRanges.size());
                        collection.designatorCount = static_cast<std::uint32_t>(local.designators.size());
                        collection.usage = local.usages.empty() ? Types::Usage{} : local.usages.front().first;
                        if(value > std::numeric_limits<std::uint8_t>::max())
                        {
                            return failure(Code::InvalidData, "A Collection type exceeds its one-byte field.");
                        }
                        collection.type = static_cast<Types::CollectionType>(static_cast<std::uint8_t>(value));
                        descriptor.usageRanges.insert(descriptor.usageRanges.end(), local.usages.begin(), local.usages.end());
                        descriptor.stringRanges.insert(descriptor.stringRanges.end(), local.strings.begin(), local.strings.end());
                        descriptor.designatorRanges.insert(descriptor.designatorRanges.end(), local.designators.begin(), local.designators.end());
                        descriptor.collections.push_back(collection);
                        collectionStack.push_back(static_cast<std::uint32_t>(descriptor.collections.size() - 1));
                        if(value > static_cast<std::uint32_t>(Types::CollectionType::UsageModifier))
                        {
                            descriptor.complete = false;
                        }
                        local.clear();
                        break;
                    }
                    case 12:
                        if(value != 0 || collectionStack.empty())
                        {
                            return failure(Code::InvalidData, "End Collection has no matching Collection item.");
                        }
                        collectionStack.pop_back();
                        local.clear();
                        break;
                    default:
                        if(!appendOpaque(descriptor, bytes, itemOffset, dataLength + 1, type, tag))
                        {
                            return failure(Code::SizeLimitExceeded, "Opaque descriptor data exceeds the configured representation limits.");
                        }
                        local.clear();
                        break;
                    }
                    continue;
                }

                if(!appendOpaque(descriptor, bytes, itemOffset, dataLength + 1, type, tag))
                {
                    return failure(Code::SizeLimitExceeded, "Opaque descriptor data exceeds the configured representation limits.");
                }
            }

            // Validate final state before building report field indexes.
            if(!globalStack.empty() || !collectionStack.empty() || !local.usages.empty() || !local.strings.empty() || !local.designators.empty() ||
               local.usageMinimum.has_value() || local.stringMinimum.has_value() || local.designatorMinimum.has_value() || local.delimiterSet != 0)
            {
                return failure(Code::InvalidData, "The descriptor ends with an unclosed collection, item range, or Global Push.");
            }
            if(sawNumberedReport && sawUnnumberedReport)
            {
                return failure(Code::InvalidData, "A descriptor cannot mix numbered and unnumbered reports.");
            }
            descriptor.usesReportIds = sawNumberedReport;

            descriptor.reports.reserve(reports.size());
            for(PendingReport &pending : reports)
            {
                if(descriptor.reportFieldIndices.size() > std::numeric_limits<std::uint32_t>::max() - pending.fieldIndices.size())
                {
                    return failure(Code::SizeLimitExceeded, "The report field index table exceeds the supported size.");
                }
                pending.layout.fieldIndexOffset = static_cast<std::uint32_t>(descriptor.reportFieldIndices.size());
                pending.layout.fieldCount = static_cast<std::uint32_t>(pending.fieldIndices.size());
                descriptor.reportFieldIndices.insert(descriptor.reportFieldIndices.end(), pending.fieldIndices.begin(), pending.fieldIndices.end());
                descriptor.reports.push_back(pending.layout);
            }

            return DescriptorResult::success(std::move(descriptor));
        }
        catch(const std::bad_alloc &)
        {
            return failure(Code::OutOfMemory);
        }
        catch(...)
        {
            return failure(Code::Unknown, "The report descriptor could not be parsed.");
        }
    }

    /// ------------------------------------------------------------
    /// Descriptor lookup
    /// ------------------------------------------------------------

    const Types::ReportLayout *findReport(const Types::Descriptor &descriptor, Types::ReportType type, std::uint8_t reportId) noexcept
    {
        for(const Types::ReportLayout &report : descriptor.reports)
        {
            if(report.type == type && report.reportId == reportId)
            {
                return &report;
            }
        }
        return nullptr;
    }

    const Types::UsageRange *usageRange(const Types::Descriptor &descriptor, const Types::Field &field, std::size_t usageIndex) noexcept
    {
        if(field.usageCount == 0 || field.usageOffset > descriptor.usageRanges.size() ||
           field.usageCount > descriptor.usageRanges.size() - field.usageOffset)
        {
            return nullptr;
        }

        std::size_t remaining = usageIndex;
        for(std::size_t index = field.usageOffset; index < static_cast<std::size_t>(field.usageOffset) + field.usageCount; ++index)
        {
            const Types::UsageRange &range = descriptor.usageRanges[index];
            const std::size_t length = range.last.id >= range.first.id ? static_cast<std::size_t>(range.last.id - range.first.id) + 1 : 0;
            if(remaining < length)
            {
                return &range;
            }
            remaining -= length;
        }
        return nullptr;
    }

    std::optional<Types::Usage> usageAt(const Types::Descriptor &descriptor, const Types::Field &field, std::size_t usageIndex) noexcept
    {
        const bool nativeButtonStates =
            descriptor.source == Types::DescriptorSource::NativeCapabilities && field.reportType == Types::ReportType::Input && field.button;
        if((!field.flags.variable && !nativeButtonStates) || usageIndex >= field.reportCount || field.usageCount == 0 ||
           field.usageOffset > descriptor.usageRanges.size() || field.usageCount > descriptor.usageRanges.size() - field.usageOffset)
        {
            return std::nullopt;
        }

        std::size_t remaining = usageIndex;
        std::optional<Types::Usage> lastUsage;
        const std::size_t end = static_cast<std::size_t>(field.usageOffset) + field.usageCount;
        for(std::size_t index = field.usageOffset; index < end; ++index)
        {
            const Types::UsageRange &range = descriptor.usageRanges[index];
            if(range.delimiterSet != 0)
            {
                continue;
            }
            if(range.first.page != range.last.page || range.last.id < range.first.id)
            {
                return std::nullopt;
            }

            const std::size_t count = static_cast<std::size_t>(range.last.id - range.first.id) + 1U;
            lastUsage = range.last;
            if(remaining < count)
            {
                return Types::Usage{range.first.page, static_cast<std::uint16_t>(range.first.id + remaining)};
            }
            remaining -= count;
        }

        if(field.flags.variable)
        {
            return lastUsage;
        }
        return std::nullopt;
    }
} // namespace GameWIP::HID
