/// @file decoder.h
/// @brief Optional generic HID Digitizer decoder registration.
#pragma once

#include "status/result.h"

namespace GameWIP::Input
{
    class System;
}

namespace GameWIP::Input::Extensions::Digitizer
{
    /// @brief Registers the generic HID Digitizer decoder with an Input system.
    /// @param system Closed Input system that will own the decoder.
    /// @return Operation status.
    /// @details The decoder matches parsed HID Digitizer usages and does not use vendor or product identifiers. It publishes contact controls and
    ///          named source-level values, suppressing native fields represented by those outputs while receiving their observations privately.
    ///          Digitizer Scan Time is suppressed without a replacement output because it is report metadata, not a user-facing control. Unmapped
    ///          scalar HID fields remain visible. It does not decode buffered-byte payloads, request raw or Feature reports, or open a HID
    ///          transport. Input can group a matching HID source and Windows Precision Touchpad source on one logical device; the decoder leaves the
    ///          OS touch stream intact.
    [[nodiscard]] GameWIP::Status::Types::Result<void> addTo(GameWIP::Input::System &system) noexcept;
} // namespace GameWIP::Input::Extensions::Digitizer
