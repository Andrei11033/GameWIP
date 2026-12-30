/// @file failure_policy.h
/// @brief Classifies Win32 HID open and report-read failures.
#pragma once

#include "input/backends/hid/win32/internal/state.h"

namespace GameWIP::Input::Internal::Backends::Hid::Win32
{
    enum class ReadFailureDisposition : std::uint8_t
    {
        Retry,                   ///< No report was ready or the read was interrupted; preserve device state.
        RetryAfterDiscontinuity, ///< Retry after marking the capture interval incomplete.
        InvalidReport,           ///< Reject the malformed report without disconnecting the interface.
        Disconnect               ///< Invalidate the interface and wait for its next usable open.
    };

    /// @brief Returns whether Raw Input is still covering a failed direct HID open.
    [[nodiscard]] constexpr bool isRecoveredByRawInputFallback(HidOpenKind kind, bool rawInputActive, GameWIP::Status::Types::Code status) noexcept
    {
        using Code = GameWIP::Status::Types::Code;
        return kind == HidOpenKind::DeviceConnection && rawInputActive &&
               (status == Code::PermissionDenied || status == Code::OpenFailed || status == Code::ResourceBusy);
    }

    /// @brief Selects the Input state transition for one HID report read failure.
    [[nodiscard]] constexpr ReadFailureDisposition readFailureDisposition(GameWIP::Status::Types::Code status) noexcept
    {
        using Code = GameWIP::Status::Types::Code;
        if(status == Code::WouldBlock || status == Code::TimedOut || status == Code::Interrupted)
        {
            return ReadFailureDisposition::Retry;
        }
        if(status == Code::ResourceBusy)
        {
            return ReadFailureDisposition::RetryAfterDiscontinuity;
        }
        if(status == Code::InvalidData)
        {
            return ReadFailureDisposition::InvalidReport;
        }
        return ReadFailureDisposition::Disconnect;
    }
} // namespace GameWIP::Input::Internal::Backends::Hid::Win32
