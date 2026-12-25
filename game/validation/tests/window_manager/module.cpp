/// @file module.cpp
/// @brief Registers WindowManager tests with the validation runner.

#include "validation/tests/registry.h"
#include "validation/tests/window_manager/window_manager_test.h"

namespace
{
    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Test::WindowManagerTestOptions options;
        options.verboseConsole = invocation.options.verboseConsole;
        options.writeReport = invocation.options.writeReport;
        options.appendReport = invocation.appendReport;
        options.reportPath = invocation.options.reportPath;
        return GameWIP::Test::runWindowManagerTests(options);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({
        .name = "window_manager",
        .order = 36,
        .run = run,
    });
} // namespace
