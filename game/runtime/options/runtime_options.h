/// @file runtime_options.h
/// @brief Runtime settings for logging, Input, and Window diagnostics.

#pragma once

#include "logger/config.h"
#include "input/types.h"
#include "runtime/settings/defaults.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <optional>
#include <string_view>

/// @brief Internal configuration for executable runtime logging, Input, and Window diagnostics.
namespace GameWIP::Game::Runtime
{
    namespace Logger = GameWIP::Logger;
    namespace InputTypes = GameWIP::Input::Types;

    /// @brief Names shared by runtime option parsing and diagnostics.
    namespace OptionNames
    {
        inline constexpr std::string_view kLogLevel = "--logLevel";
        inline constexpr std::string_view kInputDevices = "--inputDevices";
        inline constexpr std::string_view kInputDebug = "--inputDebug";
        inline constexpr std::string_view kSensorDebug = "--sensorDebug";
        inline constexpr std::string_view kWindowEvents = "--windowEvents";
        inline constexpr std::string_view kInputBackends = "--inputBackends";
        inline constexpr char kLogLevelEnvironment[] = "GAMEWIP_LOG_LEVEL";
        inline constexpr char kEventWaitEnvironment[] = "GAMEWIP_EVENT_WAIT_MS";
        inline constexpr char kDisplayIndexEnvironment[] = "GAMEWIP_DISPLAY_INDEX";
    } // namespace OptionNames

    /// @brief Settings read once before Logger initialization.
    struct Options
    {
        // Logging selection
        Logger::Types::Level minLevel = Settings::kDefaultLogLevel; ///< Minimum severity selected by the build.
        std::string_view logLevelSource = "default";                ///< Source selected for the minimum severity.

        // Diagnostic switches
        bool inputDevices = false; ///< Whether to report bounded device descriptors at Trace.
        bool inputDebug = false;   ///< Whether to report live control changes.
        bool sensorDebug = false;  ///< Whether to report sensor control changes.
        bool windowEvents = false; ///< Whether to report per-event Window details.

        // Input backend selection
        bool inputBackendsConfigured = false;                   ///< Whether --inputBackends was supplied.
        std::array<InputTypes::BackendKind, 7> inputBackends{}; ///< Optional selected Win32 backends.
        std::size_t inputBackendCount = 0;                      ///< Number of selected backends.

        // Runtime target and cadence
        std::chrono::nanoseconds eventLoopInterval{Settings::kEventLoopInterval}; ///< Input and Window pump cadence.
        std::optional<std::size_t> displayIndex;                                  ///< Optional zero-based index into enumerated displays.

        // Invalid settings
        std::string_view invalidLogLevel{};                                          ///< Invalid value retained for a startup warning.
        std::string_view invalidLogLevelSetting = OptionNames::kLogLevelEnvironment; ///< Setting with the invalid value.
        std::string_view invalidInputDevices{};                                      ///< Unsupported value supplied to --inputDevices.
        std::string_view invalidInputDebug{};                                        ///< Unsupported value supplied to --inputDebug.
        std::string_view invalidSensorDebug{};                                       ///< Unsupported value supplied to --sensorDebug.
        std::string_view invalidWindowEvents{};                                      ///< Unsupported value supplied to --windowEvents.
        std::string_view invalidInputBackends{};                                     ///< Invalid list supplied to --inputBackends.
        std::string_view invalidEventWait{};                                         ///< Invalid environment value, retained for a startup warning.
        std::string_view invalidDisplayIndex{};                                      ///< Invalid environment value, retained for a startup warning.
    };

    /// @brief Reads runtime environment settings and command-line overrides.
    /// @details Runtime option names, defaults, and fallback behavior are documented in @ref project_game_executable.
    [[nodiscard]] Options readOptions(int argc, char *const *argv) noexcept;

    /// @brief Returns the stable command-line name used to report an Input backend selection.
    [[nodiscard]] std::string_view inputBackendOptionName(InputTypes::BackendKind backend) noexcept;

    /// @brief Returns the stable text name of a Logger severity.
    [[nodiscard]] constexpr std::string_view levelName(Logger::Types::Level level) noexcept
    {
        switch(level)
        {
        case Logger::Types::Level::Trace:
            return "trace";
        case Logger::Types::Level::Debug:
            return "debug";
        case Logger::Types::Level::Info:
            return "info";
        case Logger::Types::Level::Warn:
            return "warn";
        case Logger::Types::Level::Error:
            return "error";
        case Logger::Types::Level::Fatal:
            return "fatal";
        }
        return "unknown";
    }
} // namespace GameWIP::Game::Runtime
