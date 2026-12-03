/// @file module.cpp
/// @brief Registers the DualSense protocol test module.

#include "validation/tests/dualsense/dualsense_test.h"
#include "validation/tests/registry.h"

namespace
{
    /// @brief Maps shared runner policy to DualSense test options.
    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Test::DualSenseTestOptions options;
        options.verboseConsole = invocation.options.verboseConsole;
        options.writeReport = invocation.options.writeReport;
        options.appendReport = invocation.appendReport;
        options.reportPath = invocation.options.reportPath;
        return GameWIP::Test::runDualSenseTests(options);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({
        .name = "dualsense",
        .order = 17,
        .run = run,
    });
} // namespace
