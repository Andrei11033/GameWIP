/// @file thread_name.h
/// @brief Provides best-effort naming for the calling thread.

#pragma once

#include "base/platform/thread_name.h"

#include <string_view>

namespace GameWIP::Base
{
    /// @brief Sets a best-effort diagnostic name on the calling thread.
    /// @param name ASCII diagnostic label; the platform may limit its length.
    inline void setCurrentThreadName(std::string_view name) noexcept
    {
        Platform::setCurrentThreadName(name);
    }
} // namespace GameWIP::Base
