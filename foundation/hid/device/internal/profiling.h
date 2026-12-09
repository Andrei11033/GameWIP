/// @file profiling.h
/// @brief Provides optional Tracy zones for HID device profiling builds.
#pragma once

#if defined(GAMEWIP_HID_DEVICE_TRACY_ENABLED)
#include <tracy/Tracy.hpp>

#define GAMEWIP_HID_DEVICE_PROFILE_ZONE(name) ZoneScopedN(name)
#define GAMEWIP_HID_DEVICE_PROFILE_THREAD_NAME(name) tracy::SetThreadName(name)
#else
#define GAMEWIP_HID_DEVICE_PROFILE_ZONE(name) ((void)0)
#define GAMEWIP_HID_DEVICE_PROFILE_THREAD_NAME(name) ((void)0)
#endif
