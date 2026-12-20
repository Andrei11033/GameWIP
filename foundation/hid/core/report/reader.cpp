/// @file reader.cpp
/// @brief Reads checked scalar and buffered values from HID report payloads.

#include "hid/report.h"

#include <algorithm>
#include <bit>
#include <functional>
#include <limits>
#include <string_view>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Report bit access
    /// ------------------------------------------------------------

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using UnsignedResult = GameWIP::Status::Types::Result<std::uint64_t>;
        using SignedResult = GameWIP::Status::Types::Result<std::int64_t>;
        using SizeResult = GameWIP::Status::Types::Result<std::size_t>;
        using ReportViewResult = GameWIP::Status::Types::Result<ReportView>;

        [[nodiscard]] Status failure(Code code, std::string_view message = {}) noexcept
        {
            return Status::withDiagnostic(code, message);
        }

        [[nodiscard]] UnsignedResult unsignedFailure(const Status &status) noexcept
        {
            return UnsignedResult::failure(status);
        }

        [[nodiscard]] SignedResult signedFailure(const Status &status) noexcept
        {
            return SignedResult::failure(status);
        }

        [[nodiscard]] SizeResult sizeFailure(const Status &status) noexcept
        {
            return SizeResult::failure(status);
        }

        [[nodiscard]] bool fieldMatches(
            const Types::Descriptor &descriptor,
            const Types::ReportLayout &layout,
            std::span<const std::byte> payload,
            std::size_t fieldIndex) noexcept
        {
            if(fieldIndex >= descriptor.fields.size())
            {
                return false;
            }

            const Types::Field &field = descriptor.fields[fieldIndex];
            if(field.reportIndex >= descriptor.reports.size() || &descriptor.reports[field.reportIndex] != &layout ||
               field.reportType != layout.type || field.reportId != layout.reportId || field.logicalMinimum > field.logicalMaximum ||
               field.physicalMinimum > field.physicalMaximum)
            {
                return false;
            }

            if(!field.bitOffsetKnown)
            {
                return true;
            }

            if(field.bitSize == 0 || field.reportCount == 0)
            {
                return false;
            }

            if(field.bitOffset > layout.bitLength)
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

        [[nodiscard]] std::uint64_t readBits(std::span<const std::byte> bytes, std::uint64_t bitOffset, std::uint32_t bitCount) noexcept
        {
            if((bitOffset % 8U) == 0 && (bitCount % 8U) == 0)
            {
                std::uint64_t value = 0;
                const std::size_t byteOffset = static_cast<std::size_t>(bitOffset / 8U);
                const std::size_t byteCount = static_cast<std::size_t>(bitCount / 8U);
                for(std::size_t index = 0; index < byteCount; ++index)
                {
                    value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(bytes[byteOffset + index])) << (index * 8U);
                }
                return value;
            }

            std::uint64_t value = 0;
            for(std::uint32_t bit = 0; bit < bitCount; ++bit)
            {
                const std::uint64_t sourceBit = bitOffset + bit;
                const std::uint8_t byte = std::to_integer<std::uint8_t>(bytes[static_cast<std::size_t>(sourceBit / 8U)]);
                const std::uint64_t set = (static_cast<std::uint64_t>(byte) >> (sourceBit % 8U)) & 1U;
                value |= set << bit;
            }
            return value;
        }

        [[nodiscard]] std::int64_t signExtend(std::uint64_t value, std::uint32_t bits) noexcept
        {
            if(bits == 64)
            {
                return std::bit_cast<std::int64_t>(value);
            }

            if(bits == 0)
            {
                return 0;
            }
            const std::uint64_t signBit = std::uint64_t{1} << (bits - 1U);
            if((value & signBit) == 0)
            {
                return static_cast<std::int64_t>(value);
            }
            const std::uint64_t mask = (std::uint64_t{1} << bits) - 1U;
            return -1 - static_cast<std::int64_t>((~value) & mask);
        }

        [[nodiscard]] Status countDecodedValues(const Types::Descriptor &descriptor, const Types::ReportLayout &layout, std::size_t &count) noexcept
        {
            if(layout.fieldIndexOffset > descriptor.reportFieldIndices.size() ||
               layout.fieldCount > descriptor.reportFieldIndices.size() - layout.fieldIndexOffset)
            {
                return failure(Code::InvalidData, "The report field index range is invalid.");
            }

            count = 0;
            const std::size_t end = static_cast<std::size_t>(layout.fieldIndexOffset) + layout.fieldCount;
            for(std::size_t index = layout.fieldIndexOffset; index < end; ++index)
            {
                const std::uint32_t fieldIndex = descriptor.reportFieldIndices[index];
                if(fieldIndex >= descriptor.fields.size())
                {
                    return failure(Code::InvalidData, "The report refers to a missing field.");
                }

                const Types::Field &field = descriptor.fields[fieldIndex];
                if(field.reportIndex >= descriptor.reports.size() || &descriptor.reports[field.reportIndex] != &layout ||
                   field.reportType != layout.type || field.reportId != layout.reportId)
                {
                    return failure(Code::InvalidData, "A field does not match its report layout.");
                }

                if(field.flags.constant || field.flags.bufferedBytes)
                {
                    continue;
                }

                if(field.reportCount == 0 || field.reportCount > std::numeric_limits<std::size_t>::max() - count)
                {
                    return failure(Code::InvalidData, "A decoded field has an invalid value count.");
                }
                count += field.reportCount;
            }
            return {};
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Report view validation
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<ReportView> reportView(
        const Types::Descriptor &descriptor,
        Types::ReportType type,
        std::span<const std::byte> reportBytes) noexcept
    {
        std::uint8_t reportId = 0;
        std::span<const std::byte> payload = reportBytes;
        if(descriptor.usesReportIds)
        {
            if(reportBytes.empty())
            {
                return ReportViewResult::failure(failure(Code::InvalidData, "A numbered report is missing its report ID byte."));
            }
            reportId = std::to_integer<std::uint8_t>(reportBytes.front());
            payload = reportBytes.subspan(1);
        }

        const Types::ReportLayout *layout = findReport(descriptor, type, reportId);
        if(layout == nullptr)
        {
            return ReportViewResult::failure(failure(Code::NotFound, "The report ID and type are not present in the descriptor."));
        }
        if(layout->bitLengthKnown ? payload.size() != layout->byteLength() : payload.empty() || payload.size() > layout->byteLength())
        {
            return ReportViewResult::failure(failure(Code::InvalidData, "The report payload length does not match its descriptor."));
        }

        return ReportViewResult::success({.type = type, .reportId = reportId, .payload = payload});
    }

    GameWIP::Status::Types::Result<std::size_t> maximumDecodedInputValues(const Types::Descriptor &descriptor) noexcept
    {
        std::size_t maximum = 0;
        for(const Types::ReportLayout &layout : descriptor.reports)
        {
            if(layout.type != Types::ReportType::Input)
            {
                continue;
            }

            std::size_t count = 0;
            const Status countStatus = countDecodedValues(descriptor, layout, count);
            if(!countStatus.ok())
            {
                return sizeFailure(countStatus);
            }
            maximum = std::max(maximum, count);
        }
        return SizeResult::success(maximum);
    }

    GameWIP::Status::Types::Result<std::size_t> decodeInputReport(
        const Types::Descriptor &descriptor,
        std::span<const std::byte> reportBytes,
        std::span<Types::DecodedInputValue> destination) noexcept
    {
        if(descriptor.source != Types::DescriptorSource::ReportDescriptor)
        {
            return SizeResult::failure(failure(Code::Unsupported, "The descriptor source does not expose portable report bit offsets."));
        }

        const ReportViewResult view = reportView(descriptor, Types::ReportType::Input, reportBytes);
        if(!view.ok())
        {
            return sizeFailure(view.status());
        }

        const Types::ReportLayout *layout = findReport(descriptor, Types::ReportType::Input, view.value().reportId);
        if(layout == nullptr)
        {
            return SizeResult::failure(failure(Code::NotFound, "The Input report layout is not present in the descriptor."));
        }

        std::size_t required = 0;
        const Status countStatus = countDecodedValues(descriptor, *layout, required);
        if(!countStatus.ok())
        {
            return sizeFailure(countStatus);
        }
        if(destination.size() < required)
        {
            return SizeResult::failure(failure(Code::DestinationTooSmall, "The decoded-value destination is too small."));
        }

        const ReportReader reader{descriptor, view.value()};
        if(!reader.status().ok())
        {
            return sizeFailure(reader.status());
        }

        std::size_t outputIndex = 0;
        const std::size_t end = static_cast<std::size_t>(layout->fieldIndexOffset) + layout->fieldCount;
        for(std::size_t index = layout->fieldIndexOffset; index < end; ++index)
        {
            const std::uint32_t fieldIndex = descriptor.reportFieldIndices[index];
            const Types::Field &field = descriptor.fields[fieldIndex];
            if(field.flags.constant || field.flags.bufferedBytes)
            {
                continue;
            }

            const Types::InputValueKind fieldKind = decodedInputKind(field);
            for(std::uint32_t valueIndex = 0; valueIndex < field.reportCount; ++valueIndex)
            {
                if(field.logicalMinimum < 0)
                {
                    const auto value = reader.readSigned(fieldIndex, valueIndex);
                    if(!value.ok())
                    {
                        return sizeFailure(value.status());
                    }
                    const std::uint64_t rawValue = std::bit_cast<std::uint64_t>(value.value());
                    const bool nullState = field.flags.nullState && (value.value() < field.logicalMinimum || value.value() > field.logicalMaximum);
                    destination[outputIndex++] = {
                        .fieldIndex = fieldIndex,
                        .valueIndex = valueIndex,
                        .rawValue = rawValue,
                        .kind = nullState ? Types::InputValueKind::Null : fieldKind,
                    };
                }
                else
                {
                    const auto value = reader.readUnsigned(fieldIndex, valueIndex);
                    if(!value.ok())
                    {
                        return sizeFailure(value.status());
                    }
                    const bool nullState =
                        field.flags.nullState && (value.value() < static_cast<std::uint64_t>(std::max(field.logicalMinimum, 0)) ||
                                                  (field.logicalMaximum >= 0 && value.value() > static_cast<std::uint64_t>(field.logicalMaximum)));
                    destination[outputIndex++] = {
                        .fieldIndex = fieldIndex,
                        .valueIndex = valueIndex,
                        .rawValue = value.value(),
                        .kind = nullState ? Types::InputValueKind::Null : fieldKind,
                    };
                }
            }
        }
        return SizeResult::success(outputIndex);
    }

    ReportReader::ReportReader(const Types::Descriptor &descriptor, ReportView report) noexcept
        : descriptor_(&descriptor)
        , layout_(findReport(descriptor, report.type, report.reportId))
        , report_(report)
    {
        if(layout_ == nullptr)
        {
            status_ = failure(Code::NotFound, "The report ID and type are not present in the descriptor.");
            return;
        }

        if(layout_->bitLengthKnown ? report.payload.size() != layout_->byteLength()
                                   : report.payload.empty() || report.payload.size() > layout_->byteLength())
        {
            status_ = failure(Code::InvalidData, "The report payload length does not match its descriptor.");
        }
    }

    GameWIP::Status::Types::Status ReportReader::status() const noexcept
    {
        return status_;
    }

    /// ------------------------------------------------------------
    /// Typed value reading
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::uint64_t> ReportReader::readUnsigned(std::size_t fieldIndex, std::size_t valueIndex) const noexcept
    {
        if(!status_.ok())
        {
            return unsignedFailure(status_);
        }

        if(!fieldMatches(*descriptor_, *layout_, report_.payload, fieldIndex))
        {
            return UnsignedResult::failure(failure(Code::InvalidArgument, "The field does not belong to this report."));
        }

        const Types::Field &field = descriptor_->fields[fieldIndex];
        if(!field.bitOffsetKnown)
        {
            return UnsignedResult::failure(failure(Code::Unsupported, "The descriptor source does not expose this field's report bit offset."));
        }

        if(field.bitSize > 64)
        {
            return UnsignedResult::failure(failure(Code::Unsupported, "The field is wider than the 64-bit scalar API."));
        }

        if(valueIndex >= field.reportCount)
        {
            return UnsignedResult::failure(failure(Code::InvalidArgument, "The field value index or bit size is invalid."));
        }
        const std::uint64_t bitOffset = field.bitOffset + static_cast<std::uint64_t>(field.bitSize) * valueIndex;
        return UnsignedResult::success(readBits(report_.payload, bitOffset, field.bitSize));
    }

    GameWIP::Status::Types::Result<std::int64_t> ReportReader::readSigned(std::size_t fieldIndex, std::size_t valueIndex) const noexcept
    {
        if(!status_.ok())
        {
            return signedFailure(status_);
        }

        if(!fieldMatches(*descriptor_, *layout_, report_.payload, fieldIndex))
        {
            return SignedResult::failure(failure(Code::InvalidArgument, "The field does not belong to this report."));
        }

        const Types::Field &field = descriptor_->fields[fieldIndex];
        if(field.logicalMinimum >= 0)
        {
            const auto value = readUnsigned(fieldIndex, valueIndex);
            if(!value.ok())
            {
                return SignedResult::failure(value.status());
            }

            if(value.value() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            {
                return SignedResult::failure(failure(Code::InvalidData, "The unsigned field value cannot be represented as signed."));
            }
            return SignedResult::success(static_cast<std::int64_t>(value.value()));
        }

        // Sign-extend fields whose logical range includes negative values.
        const auto value = readUnsigned(fieldIndex, valueIndex);
        if(!value.ok())
        {
            return SignedResult::failure(value.status());
        }
        return SignedResult::success(signExtend(value.value(), field.bitSize));
    }

    GameWIP::Status::Types::Result<std::size_t> ReportReader::readBytes(std::size_t fieldIndex, std::span<std::byte> destination) const noexcept
    {
        if(!status_.ok())
        {
            return sizeFailure(status_);
        }

        if(!fieldMatches(*descriptor_, *layout_, report_.payload, fieldIndex))
        {
            return SizeResult::failure(failure(Code::InvalidArgument, "The field does not belong to this report."));
        }

        const Types::Field &field = descriptor_->fields[fieldIndex];
        if(!field.bitOffsetKnown)
        {
            return SizeResult::failure(failure(Code::Unsupported, "The descriptor source does not expose this field's report bit offset."));
        }

        if(!field.flags.bufferedBytes || field.bitSize != 8 || field.bitOffset % 8U != 0)
        {
            return SizeResult::failure(failure(Code::InvalidArgument, "The field is not a byte-aligned buffered field."));
        }

        if(destination.size() < field.reportCount)
        {
            return SizeResult::failure(failure(Code::DestinationTooSmall, "The destination cannot hold the buffered field."));
        }

        const std::size_t sourceOffset = static_cast<std::size_t>(field.bitOffset / 8U);
        const std::size_t count = field.reportCount;
        const std::span<const std::byte> source = report_.payload.subspan(sourceOffset, count);
        if(std::less<const std::byte *>{}(source.data(), destination.data()))
        {
            std::copy_backward(source.begin(), source.end(), destination.begin() + static_cast<std::ptrdiff_t>(count));
        }
        else
        {
            std::copy(source.begin(), source.end(), destination.begin());
        }
        return SizeResult::success(count);
    }
} // namespace GameWIP::HID
