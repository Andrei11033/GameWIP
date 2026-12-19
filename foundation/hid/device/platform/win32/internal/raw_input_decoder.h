/// @file raw_input_decoder.h
/// @brief Private Win32 adapter for reports delivered by Raw Input.
#pragma once

#include "hid/device.h"

#include <cstddef>
#include <memory>
#include <span>

namespace GameWIP::HID::Platform::Win32::Internal
{
    /// @brief Parses a Win32 HID interface for reports delivered by Raw Input.
    /// @details The decoder opens the interface without read or write access. Windows supplies reports through the attached Raw Input
    /// window. This object owns only the native preparsed descriptor and reusable decode state.
    class RawInputDecoder final
    {
    public:
        RawInputDecoder() noexcept;
        ~RawInputDecoder();

        RawInputDecoder(const RawInputDecoder &) = delete;
        RawInputDecoder &operator=(const RawInputDecoder &) = delete;
        RawInputDecoder(RawInputDecoder &&) noexcept;
        RawInputDecoder &operator=(RawInputDecoder &&) noexcept;

        /// @brief Opens the descriptor for an interface identified by its HID path.
        [[nodiscard]] GameWIP::Status::Types::Result<void> open(const Types::DeviceInfo &device) noexcept;

        /// @brief Closes the descriptor and releases its native decode state.
        void close() noexcept;

        /// @brief Reports whether a descriptor is ready for report decoding.
        [[nodiscard]] bool isOpen() const noexcept;

        /// @brief Returns the parsed descriptor while open.
        [[nodiscard]] const Types::Descriptor *descriptor() const noexcept;

        /// @brief Returns the maximum decoded value count required by this descriptor.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> maximumDecodedInputValues() const noexcept;

        /// @brief Decodes one Raw Input report using Windows HID capabilities.
        /// @details Removes Windows' leading zero report ID for unnumbered reports before descriptor-level decoding.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> decodeInputReport(
            std::span<const std::byte> report,
            std::span<Types::DecodedInputValue> destination) noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_{};
    };
} // namespace GameWIP::HID::Platform::Win32::Internal
