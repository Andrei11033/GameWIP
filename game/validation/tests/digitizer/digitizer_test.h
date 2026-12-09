/// @file digitizer_test.h
/// @brief Generic HID Digitizer decoder test suite.
#pragma once

#include <filesystem>

namespace GameWIP::TestSupport
{
    class Context;
}

namespace GameWIP::Test::DigitizerTests
{
    void testContactDecoding(GameWIP::TestSupport::Context &context);
} // namespace GameWIP::Test::DigitizerTests

namespace GameWIP::Test
{
    struct DigitizerTestOptions
    {
        bool verboseConsole = false;
        bool writeReport = true;
        bool appendReport = false;
        std::filesystem::path reportPath = "logs/validation/digitizer_test_report.txt";
    };

    [[nodiscard]] int runDigitizerTests(const DigitizerTestOptions &options);
} // namespace GameWIP::Test
