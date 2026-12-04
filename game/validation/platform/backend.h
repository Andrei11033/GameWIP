/// @file backend.h
/// @brief Private platform contract for validation executable discovery.

#pragma once

#include <filesystem>

namespace GameWIP::Validation::Platform
{
    /// @brief Returns the running executable's native absolute path.
    /// @throws std::system_error when the operating system cannot identify the executable.
    [[nodiscard]] std::filesystem::path currentExecutablePath();
} // namespace GameWIP::Validation::Platform
