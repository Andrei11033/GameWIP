/// @file input_configuration.h
/// @brief Deterministic native-backend selections for Input tests.
#pragma once

#include "input/types.h"

#include <vector>

namespace GameWIP::Test::InputTests
{
    /// @brief Disables native providers and selects frame detail for deterministic assertions.
    /// @param captureSourceDetails Whether frames retain per-source states and observations.
    /// @param captureControlStates Whether frames retain aggregate control-state snapshots.
    [[nodiscard]] inline Input::Types::Configuration configurationWithoutNativeBackends(
        bool captureSourceDetails = true,
        bool captureControlStates = true)
    {
        Input::Types::Configuration configuration{};
        configuration.enabledBackends.emplace();
        configuration.captureSourceDetails = captureSourceDetails;
        configuration.captureControlStates = captureControlStates;
        return configuration;
    }

    /// @brief Selects only the window-message provider for Desktop attachment tests.
    [[nodiscard]] inline Input::Types::Configuration windowMessageConfiguration()
    {
        Input::Types::Configuration configuration{};
        configuration.enabledBackends = std::vector<Input::Types::BackendKind>{Input::Types::BackendKind::Win32WindowMessage};
        configuration.captureSourceDetails = true;
        configuration.captureControlStates = true;
        return configuration;
    }
} // namespace GameWIP::Test::InputTests
