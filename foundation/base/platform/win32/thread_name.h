/// @file thread_name.h
/// @brief Names the calling thread on Win32.

#pragma once

#include <processthreadsapi.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace GameWIP::Base::Platform
{
    /// @brief Sets a best-effort diagnostic name on the calling thread.
    /// @param name ASCII diagnostic label.
    inline void setCurrentThreadName(std::string_view name) noexcept
    {
        constexpr std::size_t kMaxThreadNameLength = 63;
        std::array<wchar_t, kMaxThreadNameLength + 1> wideName{};
        const std::string_view truncatedName = name.substr(0, kMaxThreadNameLength);

        std::transform(
            truncatedName.begin(),
            truncatedName.end(),
            wideName.begin(),
            [](char character)
            {
                return static_cast<wchar_t>(static_cast<unsigned char>(character));
            });

        static_cast<void>(::SetThreadDescription(::GetCurrentThread(), wideName.data()));
    }
} // namespace GameWIP::Base::Platform
