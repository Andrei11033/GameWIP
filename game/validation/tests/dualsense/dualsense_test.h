/// @file dualsense_test.h
/// @brief Runtime options and entry point for DualSense protocol tests.
///
/// This header is a source-tree validation interface and is not installed.

#pragma once

#include <filesystem>

namespace GameWIP::Test
{
    /// @brief Reporting options for the DualSense protocol tests.
    struct DualSenseTestOptions
    {
        // Report output
        bool verboseConsole = false;                                                    ///< Enables full console output.
        bool writeReport = true;                                                        ///< Writes the suite report.
        bool appendReport = false;                                                      ///< Appends instead of replacing the report.
        std::filesystem::path reportPath = "logs/validation/dualsense_test_report.txt"; ///< Report destination.
    };

    /// @brief Runs DualSense identification, calibration, and report checks.
    /// @param options Report output settings.
    /// @return Zero when every check passes, nonzero otherwise.
    [[nodiscard]] int runDualSenseTests(const DualSenseTestOptions &options);
} // namespace GameWIP::Test
