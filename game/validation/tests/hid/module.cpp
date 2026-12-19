/// @file module.cpp
/// @brief Registers the HID correctness-test module.

#include "validation/tests/hid/hid_test.h"
#include "validation/tests/registry.h"

namespace
{
    /// @brief Maps shared runner policy to HID test options and runs the checks.
    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Test::HidTestOptions options;
        options.verboseConsole = invocation.options.verboseConsole;
        options.writeReport = invocation.options.writeReport;
        options.appendReport = invocation.appendReport;
        options.reportPath = invocation.options.reportPath;
        return GameWIP::Test::runHidTests(options);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({.name = "hid", .order = 16, .run = run});
} // namespace
