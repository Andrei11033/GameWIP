/// @file provider.h
/// @brief Private Win32 HID provider operations.
#pragma once

#include "input/backends/hid/win32/internal/state.h"
#include "input/internal/backend_writer.h"
#include "status/result.h"

#include <span>
#include <string_view>
#include <cstdint>

namespace GameWIP::Input::Internal
{
    struct SystemState;
}

namespace GameWIP::Input::Internal::Win32
{
    struct AttachmentState;
}

namespace GameWIP::Input::Platform::Win32
{
    [[nodiscard]] GameWIP::Status::Types::Status registerHidProvider(Internal::SystemState &state) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status initializeHidProvider(
        Internal::SystemState &state,
        HidSystemProviderState &provider,
        Internal::BackendWriter &writer) noexcept;
    void shutdownHidProvider(HidSystemProviderState &provider) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status pollHidProvider(HidSystemProviderState &provider, Internal::BackendWriter &writer) noexcept;

    [[nodiscard]] GameWIP::Status::Types::Status processRawInputHidReport(
        Internal::SystemState &state,
        HidProviderState &provider,
        const GameWIP::HID::Types::DeviceInfo &nativeInfo,
        std::span<const std::byte> report) noexcept;
    void disconnectRawInputHidDevice(Internal::SystemState &state, HidProviderState &provider, std::string_view path) noexcept;
    void detachRawInputHidDevices(Internal::SystemState &state, HidProviderState &provider) noexcept;

    [[nodiscard]] GameWIP::Status::Types::Status attachHidAttachment(
        Internal::SystemState &state,
        Internal::Win32::AttachmentState &attachment) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status handleHidAttachmentMessage(
        Internal::SystemState &state,
        Internal::Win32::AttachmentState &attachment,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status detachHidAttachment(
        Internal::SystemState &state,
        Internal::Win32::AttachmentState &attachment) noexcept;
} // namespace GameWIP::Input::Platform::Win32
