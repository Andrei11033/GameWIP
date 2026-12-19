/// @file defaults.h
/// @brief Build-selected defaults for runtime logging and event-loop cadence.

#pragma once

#include "logger/config.h"

#include <chrono>

#ifndef GAMEWIP_RUNTIME_DEFAULT_LOG_LEVEL_INFO
/// @brief Selects Info instead of Debug as the runtime's default severity.
#define GAMEWIP_RUNTIME_DEFAULT_LOG_LEVEL_INFO 0
#endif

namespace GameWIP::Game::Runtime::Settings
{
    namespace Logger = GameWIP::Logger;

    /// @brief Build-selected fallback severity when no runtime override is supplied.
    inline constexpr Logger::Types::Level kDefaultLogLevel =
#if GAMEWIP_RUNTIME_DEFAULT_LOG_LEVEL_INFO
        Logger::Types::Level::Info;
#else
        Logger::Types::Level::Debug;
#endif

    /// @brief Default cadence for combined Window and Input pumping.
    inline constexpr std::chrono::nanoseconds kEventLoopInterval{1'000'000'000 / 60};
} // namespace GameWIP::Game::Runtime::Settings
