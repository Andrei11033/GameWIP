/// @file module.cpp
/// @brief Registers the Win32 XInput backend module.

#include "input/backends/backend.h"
#include "input/backends/xinput/win32/backend_policy.h"
#include "input/backends/xinput/win32/internal/provider.h"

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_xinput() noexcept;

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_xinput() noexcept
{
    using namespace GameWIP::Input;
    return {
        .backend = Types::BackendKind::XInput,
        .priorities = Internal::Backends::XInput::Win32::kPriorities,
        .platformAvailable = true,
        .initialize = &Platform::Win32::registerXInputProvider,
    };
}
