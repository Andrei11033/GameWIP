/// @file window_manager_test.h
/// @brief Runtime options and entry point for WindowManager correctness tests.
///
/// This header is a source-tree validation interface and is not installed.

#pragma once

#include <filesystem>

namespace GameWIP::Test
{
    /// @brief Reporting options for the WindowManager tests.
    struct WindowManagerTestOptions
    {
        bool verboseConsole = false;                                                         ///< Enables full console output.
        bool writeReport = true;                                                             ///< Writes the suite report.
        bool appendReport = true;                                                            ///< Appends instead of replacing an aggregate report.
        std::filesystem::path reportPath = "logs/validation/window_manager_test_report.txt"; ///< Report destination.
    };

    /// @brief Runs WindowManager lifecycle, threading, and input-routing tests.
    [[nodiscard]] int runWindowManagerTests(const WindowManagerTestOptions &options);
} // namespace GameWIP::Test
