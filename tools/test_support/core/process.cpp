/// @file process.cpp
/// @brief Routes portable child-process requests to the selected backend.

#include "test_support/process.h"

#include "test_support/platform/backend.h"

namespace GameWIP::TestSupport
{
    Types::Process::Result runChildProcess(const Types::Process::Options &options) noexcept
    {
        return Platform::runChildProcess(options);
    }
} // namespace GameWIP::TestSupport
