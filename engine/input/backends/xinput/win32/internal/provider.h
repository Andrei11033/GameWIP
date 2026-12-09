/// @file provider.h
/// @brief Private Win32 XInput provider operations.
#pragma once

#include "input/backends/xinput/win32/internal/state.h"
#include "input/internal/backend_writer.h"
#include "status/result.h"

namespace GameWIP::Input::Internal
{
    struct SystemState;
}

namespace GameWIP::Input::Platform::Win32
{
    [[nodiscard]] GameWIP::Status::Types::Status registerXInputProvider(Internal::SystemState &state) noexcept;
    [[nodiscard]] float xInputTrigger(BYTE value) noexcept;
    [[nodiscard]] float xInputAxis(SHORT value) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status pollXInput(XInputProviderState &provider, Internal::BackendWriter &writer) noexcept;
    void loadXInput(XInputProviderState &provider) noexcept;
    void releaseXInput(XInputProviderState &provider) noexcept;
} // namespace GameWIP::Input::Platform::Win32
