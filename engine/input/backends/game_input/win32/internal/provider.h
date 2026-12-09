/// @file provider.h
/// @brief Private Win32 GameInput provider operations.
#pragma once

#include "input/backends/game_input/win32/internal/state.h"
#include "input/internal/backend_writer.h"
#include "status/result.h"

namespace GameWIP::Input::Internal
{
    struct SystemState;
}

namespace GameWIP::Input::Platform::Win32
{
    [[nodiscard]] GameWIP::Status::Types::Status registerGameInputProvider(Internal::SystemState &state) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status initializeGameInput(GameInputProviderState &provider, Internal::BackendWriter &writer) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status shutdownGameInput(GameInputProviderState &provider) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status pollGameInput(GameInputProviderState &provider, Internal::BackendWriter &writer) noexcept;
} // namespace GameWIP::Input::Platform::Win32
