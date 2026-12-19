/// @file thread_name.h
/// @brief Selects the current platform's thread-name implementation.

#pragma once

#if defined(_WIN32)
#include "base/platform/win32/thread_name.h"
#elif defined(__linux__)
#include "base/platform/linux/thread_name.h"
#elif defined(__APPLE__)
#include "base/platform/macos/thread_name.h"
#else
#error "GameWIP::Base has no thread-name implementation for this platform."
#endif
