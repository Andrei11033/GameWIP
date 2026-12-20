/// @file writer.cpp
/// @brief Writes checked scalar and buffered values into HID report payloads.

#include "hid/report.h"

#include <algorithm>
#include <cstdint>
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

        [[nodiscard]] Status failure(Code code, std::string_view message = {}) noexcept
        {
            return Status::withDiagnostic(code, message);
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

        void writeBits(std::span<std::byte> bytes, std::uint64_t bitOffset, std::uint32_t bitCount, std::uint64_t value) noexcept
        {
            if((bitOffset % 8U) == 0 && (bitCount % 8U) == 0)
            {
                const std::size_t byteOffset = static_cast<std::size_t>(bitOffset / 8U);
                const std::size_t byteCount = static_cast<std::size_t>(bitCount / 8U);
                for(std::size_t index = 0; index < byteCount; ++index)
                {
                    bytes[byteOffset + index] = static_cast<std::byte>((value >> (index * 8U)) & 0xFFU);
                }
                return;
            }

            for(std::uint32_t bit = 0; bit < bitCount; ++bit)
            {
                const std::uint64_t destinationBit = bitOffset + bit;
                const std::size_t byteIndex = static_cast<std::size_t>(destinationBit / 8U);
                const std::uint8_t bitMask = static_cast<std::uint8_t>(1U << (destinationBit % 8U));
                std::uint8_t byte = std::to_integer<std::uint8_t>(bytes[byteIndex]);
                const std::uint32_t byteBits = byte;
                const std::uint32_t maskBits = bitMask;
                byte = static_cast<std::uint8_t>(((value >> bit) & 1U) != 0 ? (byteBits | maskBits) : (byteBits & ~maskBits));
                bytes[byteIndex] = static_cast<std::byte>(byte);
            }
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Report initialization
    /// ------------------------------------------------------------

    ReportWriter::ReportWriter(
        const Types::Descriptor &descriptor,
        Types::ReportType type,
        std::uint8_t reportId,
        std::span<std::byte> payload) noexcept
        : descriptor_(&descriptor)
        , layout_(findReport(descriptor, type, reportId))
        , payload_(payload)
    {
        if(layout_ == nullptr)
        {
            status_ = failure(Code::NotFound, "The report ID and type are not present in the descriptor.");
            return;
        }
        if(layout_->bitLengthKnown ? payload.size() != layout_->byteLength() : payload.empty() || payload.size() > layout_->byteLength())
        {
            status_ = failure(Code::InvalidData, "The report payload length does not match its descriptor.");
        }
    }

    GameWIP::Status::Types::Status ReportWriter::status() const noexcept
    {
        return status_;
    }

    GameWIP::Status::Types::Status ReportWriter::clear() noexcept
    {
        if(!status_.ok())
        {
            return status_;
        }
        std::fill(payload_.begin(), payload_.end(), std::byte{0});
        return {};
    }

    /// ------------------------------------------------------------
    /// Typed value writing
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status ReportWriter::writeUnsigned(std::size_t fieldIndex, std::uint64_t value, std::size_t valueIndex) noexcept
    {
        if(!status_.ok())
        {
            return status_;
        }

        if(!fieldMatches(*descriptor_, *layout_, payload_, fieldIndex))
        {
            return failure(Code::InvalidArgument, "The field does not belong to this report.");
        }

        const Types::Field &field = descriptor_->fields[fieldIndex];
        if(!field.bitOffsetKnown)
        {
            return failure(Code::Unsupported, "The descriptor source does not expose this field's report bit offset.");
        }

        if(field.logicalMinimum < 0)
        {
            return failure(Code::InvalidArgument, "The field is signed; use writeSigned instead.");
        }

        if(field.bitSize > 64)
        {
            return failure(Code::Unsupported, "The field is wider than the 64-bit scalar API.");
        }

        if(valueIndex >= field.reportCount)
        {
            return failure(Code::InvalidArgument, "The field value index or bit size is invalid.");
        }

        if(field.logicalMaximum < 0 || (field.bitSize < 64 && value >= (std::uint64_t{1} << field.bitSize)))
        {
            return failure(Code::InvalidArgument, "The value does not fit the field bit size.");
        }

        if(value < static_cast<std::uint64_t>(field.logicalMinimum) || value > static_cast<std::uint64_t>(field.logicalMaximum))
        {
            return failure(Code::InvalidArgument, "The value is outside the field's logical range.");
        }

        const std::uint64_t bitOffset = field.bitOffset + static_cast<std::uint64_t>(field.bitSize) * valueIndex;
        writeBits(payload_, bitOffset, field.bitSize, value);
        return {};
    }

    GameWIP::Status::Types::Status ReportWriter::writeSigned(std::size_t fieldIndex, std::int64_t value, std::size_t valueIndex) noexcept
    {
        if(!status_.ok())
        {
            return status_;
        }

        if(!fieldMatches(*descriptor_, *layout_, payload_, fieldIndex))
        {
            return failure(Code::InvalidArgument, "The field does not belong to this report.");
        }

        const Types::Field &field = descriptor_->fields[fieldIndex];
        if(!field.bitOffsetKnown)
        {
            return failure(Code::Unsupported, "The descriptor source does not expose this field's report bit offset.");
        }

        if(field.bitSize > 64)
        {
            return failure(Code::Unsupported, "The field is wider than the 64-bit scalar API.");
        }

        if(valueIndex >= field.reportCount)
        {
            return failure(Code::InvalidArgument, "The field value index or bit size is invalid.");
        }

        if(field.logicalMinimum >= 0 || field.bitSize == 0)
        {
            return failure(Code::InvalidArgument, "The field is not signed according to its logical minimum.");
        }

        const std::int64_t bitMinimum =
            field.bitSize == 64 ? std::numeric_limits<std::int64_t>::min() : -static_cast<std::int64_t>(std::uint64_t{1} << (field.bitSize - 1U));
        const std::int64_t bitMaximum =
            field.bitSize == 64 ? std::numeric_limits<std::int64_t>::max() : static_cast<std::int64_t>(std::uint64_t{1} << (field.bitSize - 1U)) - 1;

        if(value < bitMinimum || value > bitMaximum || value < field.logicalMinimum || value > field.logicalMaximum)
        {
            return failure(Code::InvalidArgument, "The value does not fit the signed field bit size.");
        }

        const std::uint64_t bitOffset = field.bitOffset + static_cast<std::uint64_t>(field.bitSize) * valueIndex;
        writeBits(payload_, bitOffset, field.bitSize, static_cast<std::uint64_t>(value));
        return {};
    }

    GameWIP::Status::Types::Status ReportWriter::writeBytes(std::size_t fieldIndex, std::span<const std::byte> source) noexcept
    {
        if(!status_.ok())
        {
            return status_;
        }

        if(!fieldMatches(*descriptor_, *layout_, payload_, fieldIndex))
        {
            return failure(Code::InvalidArgument, "The field does not belong to this report.");
        }

        const Types::Field &field = descriptor_->fields[fieldIndex];
        if(!field.bitOffsetKnown)
        {
            return failure(Code::Unsupported, "The descriptor source does not expose this field's report bit offset.");
        }

        if(!field.flags.bufferedBytes || field.bitSize != 8 || field.bitOffset % 8U != 0)
        {
            return failure(Code::InvalidArgument, "The field is not a byte-aligned buffered field.");
        }

        if(source.size() != field.reportCount)
        {
            return failure(Code::InvalidArgument, "The source length must match the buffered field.");
        }

        const std::size_t destinationOffset = static_cast<std::size_t>(field.bitOffset / 8U);
        const std::span<std::byte> destination = std::span<std::byte>{payload_}.subspan(destinationOffset, source.size());
        if(std::less<const std::byte *>{}(source.data(), destination.data()))
        {
            std::copy_backward(source.begin(), source.end(), destination.end());
        }
        else
        {
            std::copy(source.begin(), source.end(), destination.begin());
        }
        return {};
    }
} // namespace GameWIP::HID
