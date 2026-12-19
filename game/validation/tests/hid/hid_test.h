/// @file hid_test.h
/// @brief Runtime options and entry point for HID report tests.
///
/// This header is a source-tree validation interface and is not installed.

#pragma once

#include <filesystem>

namespace GameWIP::Test
{
    /// @brief Reporting options for the HID report tests.
    struct HidTestOptions
    {
        // Report output
        bool verboseConsole = false;                                              ///< Enables full console output.
        bool writeReport = true;                                                  ///< Writes the suite report.
        bool appendReport = false;                                                ///< Appends instead of replacing the report.
        std::filesystem::path reportPath = "logs/validation/hid_test_report.txt"; ///< Report destination.
    };

    /// @brief Runs HID descriptor and report codec checks.
    /// @param options Report output settings.
    /// @return Zero when every check passes, nonzero otherwise.
    [[nodiscard]] int runHidTests(const HidTestOptions &options);
} // namespace GameWIP::Test
