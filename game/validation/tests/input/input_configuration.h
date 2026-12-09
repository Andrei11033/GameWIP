/// @file input_configuration.h
/// @brief Deterministic native-backend selections for Input tests.
#pragma once

#include "input/types.h"

#include <vector>

namespace GameWIP::Test::InputTests
{
    /// @brief Disables native providers and captures source details for element-level assertions.
    /// @param captureSourceDetails Whether frames retain per-source states and observations.
    [[nodiscard]] inline Input::Types::Configuration configurationWithoutNativeBackends(bool captureSourceDetails = true)
    {
        Input::Types::Configuration configuration{};
        configuration.enabledBackends.emplace();
        configuration.captureSourceDetails = captureSourceDetails;
        return configuration;
    }

    /// @brief Selects only the window-message provider for Desktop attachment tests.
    [[nodiscard]] inline Input::Types::Configuration windowMessageConfiguration()
    {
        Input::Types::Configuration configuration{};
        configuration.enabledBackends = std::vector<Input::Types::BackendKind>{Input::Types::BackendKind::Win32WindowMessage};
        configuration.captureSourceDetails = true;
        return configuration;
    }
} // namespace GameWIP::Test::InputTests
