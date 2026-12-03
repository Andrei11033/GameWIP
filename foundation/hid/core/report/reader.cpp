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
        using Code = GameWIP::Status::Types::Code;
        using Status = GameWIP::Status::Types::Status;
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
            std::uint64_t value = 0;
            for(std::uint32_t bit = 0; bit < bitCount; ++bit)
            {
                const std::uint64_t sourceBit = bitOffset + bit;
                const std::uint8_t byte = std::to_integer<std::uint8_t>(bytes[static_cast<std::size_t>(sourceBit / 8U)]);
                const std::uint64_t set = (byte >> (sourceBit % 8U)) & 1U;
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
