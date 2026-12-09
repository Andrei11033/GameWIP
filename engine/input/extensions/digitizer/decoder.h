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
    /// @details The decoder matches declared HID Digitizer usages and does not use vendor or product identifiers. It publishes contact-level controls
    ///          and suppresses only native fields represented by those controls while requesting their observations internally; unrelated HID fields
    ///          remain visible. Digitizer Scan Time is treated as source-level metadata and suppressed for recognized digitizer sources. Raw report
    ///          capture is not enabled. A matching HID source is added to the same logical device as any other source that reports the same persistent
    ///          device identity, including a Windows Precision Touchpad source.
    [[nodiscard]] GameWIP::Status::Types::Result<void> addTo(GameWIP::Input::System &system) noexcept;
} // namespace GameWIP::Input::Extensions::Digitizer
