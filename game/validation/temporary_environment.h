/// @file temporary_environment.h
/// @brief Scoped temporary-directory policy shared by validation runners.

#pragma once

#include "test_support/process.h"

#include <filesystem>
#include <optional>
#include <string_view>

namespace GameWIP::Validation
{
    /// @brief Scopes temporary-directory environment variables for a validation run.
    class ScopedTemporaryEnvironment
    {
    public:
        /// @brief Creates the directory and installs its environment overrides.
        /// @param root Temporary directory for this runner.
        /// @param diagnosticName Runner name used in failure messages.
        ScopedTemporaryEnvironment(const std::filesystem::path &root, std::string_view diagnosticName);

        /// @brief Reports whether all temporary environment overrides were installed.
        [[nodiscard]] bool ready() const noexcept;

    private:
        // Process-state lifetime must outlive the environment guards.
        std::optional<TestSupport::ScopedProcessState> processState_;
        std::optional<TestSupport::ScopedEnvironmentVariable> temporaryDirectory_;
        std::optional<TestSupport::ScopedEnvironmentVariable> temporaryDirectoryAlias_;
        std::optional<TestSupport::ScopedEnvironmentVariable> posixTemporaryDirectory_;
        bool ready_ = false;
    };
} // namespace GameWIP::Validation
