/// @file thread_name.h
/// @brief Selects the current platform's thread-name implementation.

#pragma once

#include <string_view>

#if defined(_WIN32)
#include "base/platform/win32/thread_name.h"
#elif defined(__linux__)
#include "base/platform/linux/thread_name.h"
#elif defined(__APPLE__)
#include "base/platform/macos/thread_name.h"
#else
namespace GameWIP::Base::Platform
{
    /// @brief Does nothing on platforms without a thread-name implementation.
    inline void setCurrentThreadName(std::string_view) noexcept
    {
    }
} // namespace GameWIP::Base::Platform
#endif
