/// @file decoder.h
/// @brief Optional DualSense decoder registration.
#pragma once

#include "status/result.h"

namespace GameWIP::Input
{
    class System;
}

namespace GameWIP::Input::Extensions::DualSense
{
    /// @brief Registers the DualSense decoder with an Input system.
    /// @param system Closed Input system that will own the decoder.
    /// @return Operation status.
    [[nodiscard]] GameWIP::Status::Types::Result<void> addTo(GameWIP::Input::System &system) noexcept;
} // namespace GameWIP::Input::Extensions::DualSense
