/// @file raw_input_decoder.h
/// @brief Win32 adapter for HID reports delivered by Raw Input.
#pragma once

#include "hid/device.h"

#include <cstddef>
#include <memory>
#include <span>

namespace GameWIP::HID::Win32
{
    /// @brief Parses a Win32 HID interface for reports delivered by Raw Input.
    /// @details The decoder opens the interface without read or write access. Windows supplies reports through the attached Raw Input
    /// window. This object owns only the native preparsed descriptor and reusable decode state; it does not register for Raw Input.
    /// @note Serialize operations on the same decoder, including open and close.
    class RawInputDecoder final
    {
    public:
        RawInputDecoder() noexcept;
        ~RawInputDecoder();

        RawInputDecoder(const RawInputDecoder &) = delete;
        RawInputDecoder &operator=(const RawInputDecoder &) = delete;
        RawInputDecoder(RawInputDecoder &&) noexcept;
        RawInputDecoder &operator=(RawInputDecoder &&) noexcept;

        /// @brief Closes any existing descriptor and opens the interface identified by its UTF-8 HID path.
        /// @return Success or a failure, including InvalidArgument for an empty path.
        [[nodiscard]] GameWIP::Status::Types::Result<void> open(const Types::DeviceInfo &device) noexcept;

        /// @brief Closes the descriptor and releases its native decode state.
        void close() noexcept;

        /// @brief Reports whether a descriptor is ready for report decoding.
        [[nodiscard]] bool isOpen() const noexcept;

        /// @brief Returns the parsed descriptor while open, or null when closed.
        /// @note The pointer remains valid until the open state is closed, replaced, or destroyed.
        [[nodiscard]] const Types::Descriptor *descriptor() const noexcept;

        /// @brief Returns the maximum decoded value count required by this descriptor.
        /// @return Required value capacity, or NotOpen when closed.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> maximumDecodedInputValues() const noexcept;

        /// @brief Decodes one Raw Input report using Windows HID capabilities.
        /// @details Removes Windows' leading zero report ID for unnumbered reports before descriptor-level decoding.
        /// @param report Complete Raw Input HID report, including the native report-ID prefix.
        /// @param destination Caller-owned storage for decoded values.
        /// @return Number of values written, or a failure including NotOpen when closed.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> decodeInputReport(
            std::span<const std::byte> report,
            std::span<Types::DecodedInputValue> destination) noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_{};
    };
} // namespace GameWIP::HID::Win32
