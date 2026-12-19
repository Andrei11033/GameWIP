/// @file decoder.h
/// @brief Optional numbered StandardIds for nonstandard HID controls.
#pragma once

#include "status/result.h"

namespace GameWIP::Input
{
    class System;
}

namespace GameWIP::Input::Extensions::HidControls
{
    /// @brief Registers device-local numbered StandardIds for nonstandard HID controls.
    /// @param system Closed Input system that will own the decoder.
    /// @return Operation status.
    /// @details It assigns device-local Generic IDs such as Button 1 and Axis 1 in the existing StandardId field. It annotates descriptors only;
    ///          values and control transitions are unchanged. Identity updates use the usual device-change event. Pair a Generic ID with the
    ///          logical device identity and retain the HID ID to verify bindings after descriptor changes.
    [[nodiscard]] GameWIP::Status::Types::Result<void> addTo(GameWIP::Input::System &system) noexcept;
} // namespace GameWIP::Input::Extensions::HidControls
