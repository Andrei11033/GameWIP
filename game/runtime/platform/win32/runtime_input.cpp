/// @file runtime_input.cpp
/// @brief Applies runtime Input settings and reports Win32 backend status.

#include "runtime/platform/win32/runtime_input.h"

#include "runtime/platform/win32/input_backends.h"

#include <cstddef>
#include <utility>
#include <vector>

namespace GameWIP::Game::Runtime
{
    void RuntimeInput::applyBackendSelection(const Options &options, Input::Types::Configuration &configuration)
    {
        if(!options.inputBackendsConfigured)
        {
            return;
        }

        std::vector<Input::Types::BackendKind> enabledBackends;
        enabledBackends.reserve(options.inputBackendCount);
        for(std::size_t index = 0; index < options.inputBackendCount; ++index)
        {
            enabledBackends.push_back(options.inputBackends[index]);
        }
        configuration.enabledBackends = std::move(enabledBackends);
    }

    void RuntimeInput::logBackends(const Input::System &system)
    {
        Platform::Win32::logInputBackends(system);
    }
} // namespace GameWIP::Game::Runtime
