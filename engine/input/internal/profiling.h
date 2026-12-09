/// @file profiling.h
/// @brief Provides optional Tracy zones for Input profiling builds.
#pragma once

#if defined(GAMEWIP_INPUT_TRACY_ENABLED)
#include <tracy/Tracy.hpp>

#define GAMEWIP_INPUT_PROFILE_ZONE(name) ZoneScopedN(name)
#define GAMEWIP_INPUT_PROFILE_TEXT(text) ZoneText((text).data(), (text).size())
#define GAMEWIP_INPUT_PROFILE_THREAD_NAME(name) tracy::SetThreadName(name)
#else
#define GAMEWIP_INPUT_PROFILE_ZONE(name) ((void)0)
#define GAMEWIP_INPUT_PROFILE_TEXT(text) ((void)0)
#define GAMEWIP_INPUT_PROFILE_THREAD_NAME(name) ((void)0)
#endif
