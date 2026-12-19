/// @file thread_name.h
/// @brief Names the calling thread on Linux.

#pragma once

#include <sys/prctl.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace GameWIP::Base::Platform
{
    /// @brief Sets the calling thread's Linux task name.
    /// @param name ASCII diagnostic label, truncated to 15 characters.
    inline void setCurrentThreadName(std::string_view name) noexcept
    {
        constexpr std::size_t kMaxThreadNameLength = 15;
        std::array<char, kMaxThreadNameLength + 1> nativeName{};
        const std::string_view truncatedName = name.substr(0, kMaxThreadNameLength);

        std::copy(truncatedName.begin(), truncatedName.end(), nativeName.begin());

        static_cast<void>(::prctl(PR_SET_NAME, nativeName.data(), 0, 0, 0));
    }
} // namespace GameWIP::Base::Platform
