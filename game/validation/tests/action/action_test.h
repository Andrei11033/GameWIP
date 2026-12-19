/// @file action_test.h
/// @brief Runtime options and entry point for Action validation.
///
/// This header is a source-tree validation interface and is not installed.

#pragma once

#include <filesystem>

namespace GameWIP::Test
{
    /// @brief Reporting options for the Action tests.
    struct ActionTestOptions
    {
        // Report output
        bool verboseConsole = false;                                                 ///< Enables full console output.
        bool writeReport = true;                                                     ///< Writes the suite report.
        bool appendReport = true;                                                    ///< Appends instead of replacing an aggregate report.
        std::filesystem::path reportPath = "logs/validation/action_test_report.txt"; ///< Report destination.
    };

    /// @brief Runs the Action behavior and validation suites.
    [[nodiscard]] int runActionTests(const ActionTestOptions &options);
} // namespace GameWIP::Test
