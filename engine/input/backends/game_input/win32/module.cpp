/// @file module.cpp
/// @brief Registers the Win32 GameInput backend module.

#include "input/backends/backend.h"
#include "input/backends/game_input/win32/backend_policy.h"
#include "input/backends/game_input/win32/internal/provider.h"

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_game_input() noexcept;

GameWIP::Input::Internal::Backends::Module gamewip_input_backend_game_input() noexcept
{
    using namespace GameWIP::Input;
    return {
        .backend = Types::BackendKind::GameInput,
        .priorities = Internal::Backends::GameInput::Win32::kPriorities,
        .platformAvailable = true,
        .initialize = &Platform::Win32::registerGameInputProvider,
    };
}
