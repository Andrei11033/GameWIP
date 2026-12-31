/// @file builder.cpp
/// @brief Emits canonical HID report descriptors from structured definitions.

#include "hid/builder.h"
#include "hid/descriptor.h"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <string_view>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Descriptor encoding helpers
    /// ------------------------------------------------------------

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using DescriptorResult = GameWIP::Status::Types::Result<std::vector<std::byte>>;

        [[nodiscard]] Status failure(Code code, std::string_view message = {}) noexcept
        {
            return Status::withDiagnostic(code, message);
        }

        [[nodiscard]] DescriptorResult resultFailure(Code code, std::string_view message = {}) noexcept
        {
            return DescriptorResult::failure(Status::withDiagnostic(code, message));
        }

        [[nodiscard]] std::uint8_t shortestLength(std::uint32_t value) noexcept
        {
            if(value <= 0xFFU)
            {
                return 1;
            }
            if(value <= 0xFFFFU)
            {
                return 2;
            }
            return 4;
        }

        [[nodiscard]] std::uint8_t shortestSignedLength(std::int64_t value) noexcept
        {
            if(value >= -128 && value <= 127)
            {
                return 1;
            }
            if(value >= -32768 && value <= 32767)
            {
                return 2;
            }
            return 4;
        }

        [[nodiscard]] bool validReportType(Types::ReportType type) noexcept
        {
            return type == Types::ReportType::Input || type == Types::ReportType::Output || type == Types::ReportType::Feature;
        }

        [[nodiscard]] std::uint32_t fieldFlags(Types::FieldFlags flags) noexcept
        {
            return (flags.constant ? 0x001U : 0U) | (flags.variable ? 0x002U : 0U) | (flags.relative ? 0x004U : 0U) | (flags.wrap ? 0x008U : 0U) |
                   (flags.nonLinear ? 0x010U : 0U) | (flags.noPreferredState ? 0x020U : 0U) | (flags.nullState ? 0x040U : 0U) |
                   (flags.volatileValue ? 0x080U : 0U) | (flags.bufferedBytes ? 0x100U : 0U);
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Descriptor construction
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> DescriptorBuilder::beginCollection(const CollectionDefinition &definition)
    {
        if(failed_)
        {
            return failure(Code::InvalidData, "The descriptor builder has already failed.");
        }

        if(definition.usages.empty() || !definition.usages.front().first.isValid() ||
           static_cast<std::uint8_t>(definition.type) > static_cast<std::uint8_t>(Types::CollectionType::UsageModifier))
        {
            failed_ = true;
            return failure(Code::InvalidArgument, "A collection requires a valid usage and collection type.");
        }

        try
        {
            Status status = appendLocalItems(definition.usages, definition.strings, definition.designators);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendItem(0, 10, static_cast<std::uint8_t>(definition.type));
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            ++collectionDepth_;
            return {};
        }
        catch(const std::bad_alloc &)
        {
            failed_ = true;
            return failure(Code::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<void> DescriptorBuilder::beginCollection(Types::Usage usage, Types::CollectionType type)
    {
        const Types::UsageRange usageRange{.first = usage, .last = usage};
        const CollectionDefinition definition{.usages = std::span(&usageRange, 1), .type = type};
        return beginCollection(definition);
    }

    GameWIP::Status::Types::Result<void> DescriptorBuilder::addField(const FieldDefinition &definition)
    {
        // Validate the field before changing builder state.
        if(failed_)
        {
            return failure(Code::InvalidData, "The descriptor builder has already failed.");
        }

        if(collectionDepth_ == 0 || !validReportType(definition.reportType) || (definition.usages.empty() && !definition.flags.constant) ||
           definition.bitSize == 0 || definition.reportCount == 0 || (definition.flags.bufferedBytes && definition.bitSize != 8) ||
           (definition.reportId == 0 && reportIdMode_ == 2) || (definition.reportId != 0 && reportIdMode_ == 1) || definition.unitExponent < -8 ||
           definition.unitExponent > 7 || definition.logicalMinimum > definition.logicalMaximum ||
           definition.physicalMinimum > definition.physicalMaximum || definition.logicalMaximum > std::numeric_limits<std::uint32_t>::max() ||
           definition.physicalMaximum > std::numeric_limits<std::uint32_t>::max() ||
           (definition.logicalMinimum < 0 && definition.logicalMaximum > std::numeric_limits<std::int32_t>::max()) ||
           (definition.physicalMinimum < 0 && definition.physicalMaximum > std::numeric_limits<std::int32_t>::max()))
        {
            failed_ = true;
            return failure(Code::InvalidArgument, "The report field definition is invalid or conflicts with earlier fields.");
        }
        for(const Types::UsageRange &range : definition.usages)
        {
            if(range.first.page != range.last.page || range.first.id > range.last.id)
            {
                failed_ = true;
                return failure(Code::InvalidArgument, "A usage range must be ordered and remain on one usage page.");
            }
        }

        const auto validIndexRanges = [](std::span<const Types::LocalIndexRange> ranges) noexcept
        {
            return std::all_of(
                ranges.begin(),
                ranges.end(),
                [](const Types::LocalIndexRange &range)
                {
                    return range.first <= range.last;
                });
        };

        if(!validIndexRanges(definition.strings) || !validIndexRanges(definition.designators))
        {
            failed_ = true;
            return failure(Code::InvalidArgument, "String and designator ranges must be ordered.");
        }
        if(static_cast<std::uint64_t>(definition.bitSize) * definition.reportCount > std::uint64_t{65536} * 8U)
        {
            failed_ = true;
            return failure(Code::SizeLimitExceeded, "The report field exceeds the maximum report size.");
        }

        try
        {
            // Set report globals before writing the field's local usages.
            Status status = appendItem(1, 1, static_cast<std::uint32_t>(definition.logicalMinimum), shortestSignedLength(definition.logicalMinimum));
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendItem(
                1,
                2,
                static_cast<std::uint32_t>(definition.logicalMaximum),
                definition.logicalMinimum < 0 ? shortestSignedLength(definition.logicalMaximum) : 0xFFU);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendItem(1, 3, static_cast<std::uint32_t>(definition.physicalMinimum), shortestSignedLength(definition.physicalMinimum));
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendItem(
                1,
                4,
                static_cast<std::uint32_t>(definition.physicalMaximum),
                definition.physicalMinimum < 0 ? shortestSignedLength(definition.physicalMaximum) : 0xFFU);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendItem(1, 5, static_cast<std::uint32_t>(definition.unitExponent) & 0x0FU);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendItem(1, 6, definition.unit);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendItem(1, 7, definition.bitSize);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            // Keep report ID usage consistent across the descriptor.
            reportIdMode_ = definition.reportId == 0 ? 1 : 2;
            if(definition.reportId != 0)
            {
                status = appendItem(1, 8, definition.reportId);
                if(!status.ok())
                {
                    failed_ = true;
                    return status;
                }
            }

            status = appendItem(1, 9, definition.reportCount);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            status = appendLocalItems(definition.usages, definition.strings, definition.designators);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }

            // Finish the field with its Main item.
            const std::uint8_t mainTag =
                definition.reportType == Types::ReportType::Input ? 8 : (definition.reportType == Types::ReportType::Output ? 9 : 11);
            status = appendItem(0, mainTag, fieldFlags(definition.flags));
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }
            return {};
        }
        catch(const std::bad_alloc &)
        {
            failed_ = true;
            return failure(Code::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<void> DescriptorBuilder::endCollection() noexcept
    {
        if(failed_)
        {
            return failure(Code::InvalidData, "The descriptor builder has already failed.");
        }

        if(collectionDepth_ == 0)
        {
            failed_ = true;
            return failure(Code::InvalidArgument, "No collection is open.");
        }

        try
        {
            const Status status = appendItem(0, 12, 0, 0);
            if(!status.ok())
            {
                failed_ = true;
                return status;
            }
            --collectionDepth_;
            return {};
        }
        catch(const std::bad_alloc &)
        {
            failed_ = true;
            return failure(Code::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<std::vector<std::byte>> DescriptorBuilder::finish() && noexcept
    {
        if(failed_)
        {
            return resultFailure(Code::InvalidData, "The descriptor builder has already failed.");
        }

        if(collectionDepth_ != 0 || bytes_.empty())
        {
            return resultFailure(Code::InvalidArgument, "The descriptor must contain at least one balanced collection.");
        }

        if(bytes_.size() > 65536)
        {
            return resultFailure(Code::SizeLimitExceeded, "The generated descriptor exceeds the maximum size.");
        }
        const auto parsed = parseReportDescriptor(bytes_);
        if(!parsed.ok())
        {
            return DescriptorResult::failure(parsed.status());
        }

        if(!parsed.value().complete)
        {
            return resultFailure(Code::InvalidData, "The generated descriptor did not produce a complete parsed layout.");
        }
        return DescriptorResult::success(std::move(bytes_));
    }

    /// ------------------------------------------------------------
    /// Descriptor item emission
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status DescriptorBuilder::appendItem(std::uint8_t type, std::uint8_t tag, std::uint32_t value, std::uint8_t dataLength)
    {
        if(type > 3 || tag > 15)
        {
            return failure(Code::InvalidArgument, "A HID item type or tag is out of range.");
        }

        if(dataLength == 0xFFU)
        {
            dataLength = shortestLength(value);
        }

        if(dataLength != 0 && dataLength != 1 && dataLength != 2 && dataLength != 4)
        {
            return failure(Code::InvalidArgument, "A HID short item must use 0, 1, 2, or 4 data bytes.");
        }

        // Encode the validated short item.
        const std::uint8_t sizeCode = dataLength == 4 ? 3 : dataLength;
        const std::uint32_t prefix =
            (static_cast<std::uint32_t>(tag) << 4U) | (static_cast<std::uint32_t>(type) << 2U) | static_cast<std::uint32_t>(sizeCode);
        bytes_.push_back(static_cast<std::byte>(prefix));
        for(std::uint8_t index = 0; index < dataLength; ++index)
        {
            bytes_.push_back(static_cast<std::byte>((value >> (index * 8U)) & 0xFFU));
        }
        if(bytes_.size() > 65536)
        {
            return failure(Code::SizeLimitExceeded, "The generated descriptor exceeds the maximum size.");
        }
        return {};
    }

    GameWIP::Status::Types::Status DescriptorBuilder::appendLocalItems(
        std::span<const Types::UsageRange> usages,
        std::span<const Types::LocalIndexRange> strings,
        std::span<const Types::LocalIndexRange> designators)
    {
        std::array<bool, 256> delimiterSets{};
        std::uint8_t maximumDelimiter = 0;
        for(const Types::UsageRange &range : usages)
        {
            if(range.first.page != range.last.page || range.first.id > range.last.id)
            {
                return failure(Code::InvalidArgument, "A usage range is invalid.");
            }
            delimiterSets[range.delimiterSet] = true;
            maximumDelimiter = std::max(maximumDelimiter, range.delimiterSet);
        }
        for(const Types::LocalIndexRange &range : strings)
        {
            if(range.first > range.last)
            {
                return failure(Code::InvalidArgument, "A string range is invalid.");
            }
            delimiterSets[range.delimiterSet] = true;
            maximumDelimiter = std::max(maximumDelimiter, range.delimiterSet);
        }
        for(const Types::LocalIndexRange &range : designators)
        {
            if(range.first > range.last)
            {
                return failure(Code::InvalidArgument, "A designator range is invalid.");
            }
            delimiterSets[range.delimiterSet] = true;
            maximumDelimiter = std::max(maximumDelimiter, range.delimiterSet);
        }
        for(std::uint16_t delimiter = 1; delimiter <= maximumDelimiter; ++delimiter)
        {
            if(!delimiterSets[delimiter])
            {
                return failure(Code::InvalidArgument, "Alternative delimiter sets must be consecutive.");
            }
        }

        // Emit each alternative local-item set in descriptor order.
        std::uint8_t activeDelimiter = 0;
        const auto selectDelimiter = [&](std::uint8_t delimiter) -> Status
        {
            if(delimiter == activeDelimiter)
            {
                return {};
            }
            if(activeDelimiter != 0)
            {
                if(const Status status = appendItem(2, 10, 0, 1); !status.ok())
                {
                    return status;
                }
            }
            if(delimiter != 0)
            {
                if(const Status status = appendItem(2, 10, 1, 1); !status.ok())
                {
                    return status;
                }
            }
            activeDelimiter = delimiter;
            return {};
        };

        for(std::uint16_t delimiter = 0; delimiter <= maximumDelimiter; ++delimiter)
        {
            const std::uint8_t delimiterSet = static_cast<std::uint8_t>(delimiter);
            for(const Types::UsageRange &range : usages)
            {
                if(range.delimiterSet != delimiterSet)
                {
                    continue;
                }
                if(const Status status = selectDelimiter(delimiterSet); !status.ok())
                {
                    return status;
                }

                Status status{};
                if(range.first == range.last)
                {
                    status = appendUsage(range.first);
                }
                else
                {
                    status = appendItem(1, 0, range.first.page);
                    if(status.ok())
                    {
                        status = appendItem(2, 1, range.first.id);
                    }
                    if(status.ok())
                    {
                        status = appendItem(2, 2, range.last.id);
                    }
                }
                if(!status.ok())
                {
                    return status;
                }
            }

            const auto appendIndices = [&](std::span<const Types::LocalIndexRange> ranges, std::uint8_t minimumTag, std::uint8_t maximumTag) -> Status
            {
                for(const Types::LocalIndexRange &range : ranges)
                {
                    if(range.delimiterSet != delimiterSet)
                    {
                        continue;
                    }
                    if(const Status status = selectDelimiter(delimiterSet); !status.ok())
                    {
                        return status;
                    }

                    const std::uint8_t firstTag = range.first == range.last ? static_cast<std::uint8_t>(minimumTag - 1) : minimumTag;
                    if(const Status status = appendItem(2, firstTag, range.first); !status.ok())
                    {
                        return status;
                    }
                    if(range.first != range.last)
                    {
                        if(const Status status = appendItem(2, maximumTag, range.last); !status.ok())
                        {
                            return status;
                        }
                    }
                }
                return {};
            };

            if(const Status status = appendIndices(strings, 8, 9); !status.ok())
            {
                return status;
            }
            if(const Status status = appendIndices(designators, 4, 5); !status.ok())
            {
                return status;
            }
        }

        if(activeDelimiter != 0)
        {
            return appendItem(2, 10, 0, 1);
        }
        return {};
    }

    GameWIP::Status::Types::Status DescriptorBuilder::appendUsage(Types::Usage usage)
    {
        Status status = appendItem(1, 0, usage.page);
        if(!status.ok())
        {
            return status;
        }
        return appendItem(2, 0, usage.id);
    }
} // namespace GameWIP::HID
