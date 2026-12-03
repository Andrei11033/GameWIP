/// @file input_extensions.h
/// @brief Runtime registration for built Input extensions.
#pragma once

namespace GameWIP::Input
{
    class System;
}

namespace GameWIP::Game::Runtime
{
    /// ------------------------------------------------------------
    /// Input extension registration
    /// ------------------------------------------------------------

    /// @brief Registers all Input extensions built into the runtime.
    void registerInputExtensions(GameWIP::Input::System &input);
} // namespace GameWIP::Game::Runtime
