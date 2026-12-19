/// @file decoder_failure_test.h
/// @brief Input decoder failure-reporting validation.
#pragma once

namespace GameWIP::TestSupport
{
    class Context;
}

namespace GameWIP::Test::InputFailureTests
{
    void testDecoderFailures(GameWIP::TestSupport::Context &context);
    void testInvalidReportDetails(GameWIP::TestSupport::Context &context);
} // namespace GameWIP::Test::InputFailureTests
