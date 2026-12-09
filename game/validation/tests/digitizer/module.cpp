/// @file module.cpp
/// @brief Registers the generic HID Digitizer decoder test module.

#include "validation/tests/digitizer/digitizer_test.h"
#include "validation/tests/registry.h"

namespace
{
    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Test::DigitizerTestOptions options;
        options.verboseConsole = invocation.options.verboseConsole;
        options.writeReport = invocation.options.writeReport;
        options.appendReport = invocation.appendReport;
        options.reportPath = invocation.options.reportPath;
        return GameWIP::Test::runDigitizerTests(options);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({
        .name = "digitizer",
        .order = 18,
        .run = run,
    });
} // namespace
