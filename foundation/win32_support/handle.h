/// @file handle.h
/// @brief Ownership for Win32 handles closed with CloseHandle.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <utility>

namespace GameWIP::Win32Support
{
    /// @brief Move-only owner for a Win32 kernel handle.
    /// @details Both nullptr and INVALID_HANDLE_VALUE are non-owning. Empty and moved-from owners use INVALID_HANDLE_VALUE.
    /// @note Only use with handles documented for CloseHandle, not FindClose or other resource-specific closers.
    class UniqueHandle final
    {
    public:
        UniqueHandle() noexcept = default;
        explicit UniqueHandle(HANDLE handle) noexcept
            : handle_(handle)
        {
        }

        UniqueHandle(const UniqueHandle &) = delete;
        UniqueHandle &operator=(const UniqueHandle &) = delete;

        UniqueHandle(UniqueHandle &&other) noexcept
            : handle_(other.release())
        {
        }

        UniqueHandle &operator=(UniqueHandle &&other) noexcept
        {
            if(this != &other)
            {
                reset(other.release());
            }
            return *this;
        }

        ~UniqueHandle() noexcept
        {
            reset();
        }

        [[nodiscard]] HANDLE get() const noexcept
        {
            return handle_;
        }

        [[nodiscard]] bool isValid() const noexcept
        {
            return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
        }

        [[nodiscard]] HANDLE release() noexcept
        {
            return std::exchange(handle_, INVALID_HANDLE_VALUE);
        }

        void reset(HANDLE handle = INVALID_HANDLE_VALUE) noexcept
        {
            if(handle_ == handle)
            {
                return;
            }
            if(isValid())
            {
                CloseHandle(handle_);
            }
            handle_ = handle;
        }

    private:
        HANDLE handle_ = INVALID_HANDLE_VALUE;
    };
} // namespace GameWIP::Win32Support
