/// @file decoder_group_test.h
/// @brief Input decoder source-group regression tests.
#pragma once

namespace GameWIP::TestSupport
{
    class Context;
}

namespace GameWIP::Test::InputGroupTests
{
    void testSourceGrouping(GameWIP::TestSupport::Context &context);
    void testDescriptorViewStability(GameWIP::TestSupport::Context &context);
} // namespace GameWIP::Test::InputGroupTests
