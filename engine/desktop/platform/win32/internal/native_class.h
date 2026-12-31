/// @file native_class.h
/// @brief Shared Win32 native window-class reference management.

#pragma once

#include "desktop/platform/win32/internal/window_backend.h"

#include <cstddef>
#include <mutex>
#include <string_view>

namespace GameWIP::Desktop::Platform
{
    /// ------------------------------------------------------------
    /// Process-local class registration lifetime
    /// ------------------------------------------------------------

    class NativeClass final
    {
    public:
        template <typename MakeClass, typename BeforeRegister>
        [[nodiscard]] GameWIP::Status::Types::Status acquire(
            HINSTANCE instance,
            std::string_view operation,
            MakeClass makeClass,
            BeforeRegister beforeRegister) noexcept
        {
            std::scoped_lock lock(mutex_);
            if(users_ != 0)
            {
                ++users_;
                return {};
            }

            WNDCLASSEXW nativeClass = makeClass();
            const auto preparation = beforeRegister();
            if(!preparation.ok())
            {
                return preparation;
            }

            if(RegisterClassExW(&nativeClass) == 0)
            {
                const DWORD code = GetLastError();
                if(code != ERROR_CLASS_ALREADY_EXISTS)
                {
                    return statusFromWin32(GameWIP::Status::Types::Code::OpenFailed, code, operation);
                }
                owned_ = false;
            }
            else
            {
                owned_ = true;
            }
            instance_ = instance;
            users_ = 1;
            return {};
        }

        template <typename BeforeUnregister>
        [[nodiscard]] GameWIP::Status::Types::Status release(
            const wchar_t *name,
            std::string_view operation,
            BeforeUnregister beforeUnregister) noexcept
        {
            std::scoped_lock lock(mutex_);
            if(users_ == 0)
            {
                return {};
            }
            --users_;
            if(users_ != 0 || !owned_)
            {
                return {};
            }

            const auto preparation = beforeUnregister();
            if(!preparation.ok())
            {
                ++users_;
                return preparation;
            }
            if(UnregisterClassW(name, instance_) == FALSE)
            {
                ++users_;
                return statusFromWin32(GameWIP::Status::Types::Code::CloseFailed, GetLastError(), operation);
            }
            instance_ = nullptr;
            owned_ = false;
            return {};
        }

        [[nodiscard]] std::size_t referenceCount() noexcept
        {
            std::scoped_lock lock(mutex_);
            return users_;
        }

    private:
        std::mutex mutex_;
        std::size_t users_ = 0;
        HINSTANCE instance_ = nullptr;
        bool owned_ = false;
    };

    [[nodiscard]] inline GameWIP::Status::Types::Status noNativeClassFailure() noexcept
    {
        return {};
    }
} // namespace GameWIP::Desktop::Platform
