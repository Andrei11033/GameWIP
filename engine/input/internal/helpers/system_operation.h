/// @file system_operation.h
/// @brief Shared owner-thread and status helpers for System operations.
#pragma once

#include "input/internal/system_state.h"
#include "status/result.h"

namespace GameWIP::Input::Internal::Helpers
{
    /// ------------------------------------------------------------
    /// System operation checks
    /// ------------------------------------------------------------

    [[nodiscard]] GameWIP::Status::Types::Status makeStatus(GameWIP::Status::Types::Code code) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status requireOwner(const SystemState &state) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status requireOpenOwner(const SystemState &state) noexcept;
} // namespace GameWIP::Input::Internal::Helpers
