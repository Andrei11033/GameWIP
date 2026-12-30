/// @file test_hooks.h
/// @brief Source-tree-only deterministic hooks for WindowManager validation.
/// @warning This header is not installed and must not be used by production consumers.

#pragma once

#include "window_manager/window_manager.h"

#ifndef WINDOW_MANAGER_INTERNAL_TEST_HOOKS
#define WINDOW_MANAGER_INTERNAL_TEST_HOOKS 0
#endif

#if WINDOW_MANAGER_INTERNAL_TEST_HOOKS
namespace GameWIP::WindowManager::Internal::TestHooks
{
    /// @brief Clears all pending WindowManager failure controls.
    WINDOW_MANAGER_EXPORT void resetFailures() noexcept;

    /// @brief Makes the next Manager Input capture return ResourceBusy once.
    WINDOW_MANAGER_EXPORT void failNextInputCapture() noexcept;

    /// @brief Makes the next Window open fail with ResourceBusy before Desktop creates a native window.
    WINDOW_MANAGER_EXPORT void failNextWindowOpen() noexcept;

    /// @brief Makes the next Action processor setup return ResourceBusy once.
    WINDOW_MANAGER_EXPORT void failNextActionProcessor() noexcept;
} // namespace GameWIP::WindowManager::Internal::TestHooks
#endif
