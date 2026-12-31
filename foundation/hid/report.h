/// @file report.h
/// @brief Checked HID report payload reading and writing.
#pragma once

#include "hid/descriptor.h"

#include <cstddef>
#include <cstdint>
#include <span>

namespace GameWIP::HID
{
    /// @brief Returns the logical kind produced for a descriptor field's scalar values.
    /// @details Array fields are selectors and remain numeric, including Button-page arrays. Null is a report value, not a field kind.
    [[nodiscard]] constexpr Types::InputValueKind decodedInputKind(const Types::Field &field) noexcept
    {
        if(field.flags.variable && (field.button || (field.bitSize == 1 && field.logicalMinimum == 0 && field.logicalMaximum == 1)))
        {
            return Types::InputValueKind::Boolean;
        }
        return field.logicalMinimum < 0 ? Types::InputValueKind::SignedInteger : Types::InputValueKind::UnsignedInteger;
    }

    /// @brief Reports whether each decoded Input value represents one declared usage.
    /// @details Native capability descriptors expose button states per usage, even when the source report used an array selector.
    [[nodiscard]] constexpr bool decodedInputUsesPerUsageValues(const Types::Descriptor &descriptor, const Types::Field &field) noexcept
    {
        if(field.reportType != Types::ReportType::Input)
        {
            return false;
        }
        return field.flags.variable || (descriptor.source == Types::DescriptorSource::NativeCapabilities && field.button);
    }

    /// @brief Returns the value kind produced when an Input field is decoded from its descriptor source.
    /// @details Native capability button values are normalized to Boolean states per usage; report-descriptor arrays remain numeric selectors.
    [[nodiscard]] constexpr Types::InputValueKind decodedInputKind(const Types::Descriptor &descriptor, const Types::Field &field) noexcept
    {
        if(descriptor.source == Types::DescriptorSource::NativeCapabilities && field.reportType == Types::ReportType::Input && field.button)
        {
            return Types::InputValueKind::Boolean;
        }
        return decodedInputKind(field);
    }

    /// ------------------------------------------------------------
    /// Report view
    /// ------------------------------------------------------------

    /// @brief Borrowed report payload, with the report ID kept separate from its bytes.
    struct ReportView
    {
        // Report identity
        Types::ReportType type = Types::ReportType::Input; ///< Report direction and purpose.
        std::uint8_t reportId = 0;                         ///< Report ID, or zero when IDs are not used.

        // Report data
        std::span<const std::byte> payload{}; ///< Report bits after the optional ID prefix.
    };

    /// @brief Splits a transport report into its report ID and checked payload.
    [[nodiscard]] GameWIP::Status::Types::Result<ReportView> reportView(
        const Types::Descriptor &descriptor,
        Types::ReportType type,
        std::span<const std::byte> reportBytes) noexcept;

    /// @brief Returns the largest scalar Input report supported by a descriptor.
    /// @details Constant and buffered-byte fields are excluded. The result sizes reusable caller storage for one report.
    [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> maximumDecodedInputValues(const Types::Descriptor &descriptor) noexcept;

    /// @brief Decodes the scalar values in one Input report into caller-owned storage.
    /// @details Values remain in their descriptor-defined logical range; units and physical scaling are not applied. Buffered-byte fields remain
    /// available through ReportReader::readBytes and the original report bytes.
    [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> decodeInputReport(
        const Types::Descriptor &descriptor,
        std::span<const std::byte> reportBytes,
        std::span<Types::DecodedInputValue> destination) noexcept;

    /// ------------------------------------------------------------
    /// Report reader
    /// ------------------------------------------------------------

    /// @brief Extracts typed values from a report using its parsed layout.
    class ReportReader final
    {
    public:
        // Report validation
        /// @brief Reads values from a borrowed report payload.
        ReportReader(const Types::Descriptor &descriptor, ReportView report) noexcept;

        /// @brief Reports whether the report ID and payload length match the descriptor.
        [[nodiscard]] GameWIP::Status::Types::Status status() const noexcept;

        // Scalar values
        /// @brief Reads one unsigned scalar value from a field.
        [[nodiscard]] GameWIP::Status::Types::Result<std::uint64_t> readUnsigned(std::size_t fieldIndex, std::size_t valueIndex = 0) const noexcept;

        /// @brief Reads one signed scalar value from a field.
        [[nodiscard]] GameWIP::Status::Types::Result<std::int64_t> readSigned(std::size_t fieldIndex, std::size_t valueIndex = 0) const noexcept;

        // Buffered values
        /// @brief Copies one byte-aligned buffered field value into caller storage.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> readBytes(std::size_t fieldIndex, std::span<std::byte> destination) const noexcept;

    private:
        // Descriptor and selected layout
        const Types::Descriptor *descriptor_ = nullptr;
        const Types::ReportLayout *layout_ = nullptr;

        // Borrowed report and validation result
        ReportView report_{};
        GameWIP::Status::Types::Status status_{};
    };

    /// ------------------------------------------------------------
    /// Report writer
    /// ------------------------------------------------------------

    /// @brief Writes descriptor-defined values into caller-owned report storage.
    class ReportWriter final
    {
    public:
        // Report validation
        /// @brief Writes values into a borrowed report payload.
        ReportWriter(const Types::Descriptor &descriptor, Types::ReportType type, std::uint8_t reportId, std::span<std::byte> payload) noexcept;

        /// @brief Reports whether the report ID and payload length match the descriptor.
        [[nodiscard]] GameWIP::Status::Types::Status status() const noexcept;

        // Payload initialization
        /// @brief Clears the report payload, including constant and padding bits.
        [[nodiscard]] GameWIP::Status::Types::Result<void> clear() noexcept;

        // Scalar values
        /// @brief Writes one unsigned scalar value to a field.
        [[nodiscard]] GameWIP::Status::Types::Result<void> writeUnsigned(
            std::size_t fieldIndex,
            std::uint64_t value,
            std::size_t valueIndex = 0) noexcept;

        /// @brief Writes one signed scalar value to a field.
        [[nodiscard]] GameWIP::Status::Types::Result<void> writeSigned(
            std::size_t fieldIndex,
            std::int64_t value,
            std::size_t valueIndex = 0) noexcept;

        // Buffered values
        /// @brief Writes a byte-aligned buffered field value.
        [[nodiscard]] GameWIP::Status::Types::Result<void> writeBytes(std::size_t fieldIndex, std::span<const std::byte> source) noexcept;

    private:
        // Descriptor and selected layout
        const Types::Descriptor *descriptor_ = nullptr;
        const Types::ReportLayout *layout_ = nullptr;

        // Borrowed destination and validation result
        std::span<std::byte> payload_{};
        GameWIP::Status::Types::Status status_{};
    };
} // namespace GameWIP::HID
