/// @file module.cpp
/// @brief Registers Action tests with the validation runner.

#include "validation/tests/action/action_test.h"
#include "validation/tests/registry.h"

namespace
{
    /// @brief Applies shared runner reporting settings to Action validation.
    int run(const GameWIP::Validation::Tests::ModuleInvocation &invocation)
    {
        GameWIP::Test::ActionTestOptions options;
        options.verboseConsole = invocation.options.verboseConsole;
        options.writeReport = invocation.options.writeReport;
        options.appendReport = invocation.appendReport;
        options.reportPath = invocation.options.reportPath;
        return GameWIP::Test::runActionTests(options);
    }

    const GameWIP::Validation::Tests::Registration kRegistration({
        .name = "action",
        .order = 26,
        .run = run,
    });
} // namespace
