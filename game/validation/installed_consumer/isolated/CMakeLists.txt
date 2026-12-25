# Each isolated consumer intentionally calls find_package only once to test
# transitive package discovery.

cmake_minimum_required(VERSION "${GAMEWIP_CMAKE_MINIMUM_VERSION}")

project(GameWIPIsolatedConsumer LANGUAGES CXX)

if(WIN32)
    enable_language(RC)
endif()

if(NOT DEFINED GAMEWIP_PACKAGE_VERSION)
    message(FATAL_ERROR "GAMEWIP_PACKAGE_VERSION is required.")
endif()

set(supported_packages
    Status
    Unicode
    HID
    HIDDevice
    IO
    FileSystem
    Terminal
    Desktop
    Input
    Action
    WindowManager
    Logger
    Assert
    TestSupport
)

if(GAMEWIP_INPUT_EXTENSIONS_ENABLED)
    list(APPEND supported_packages InputDualSense)
    list(APPEND supported_packages InputDigitizer)
    list(APPEND supported_packages InputHidControls)
endif()

# Reject misspelled package selectors before configuring any target sources.
if(NOT GAMEWIP_CONSUMER_PACKAGE IN_LIST supported_packages)
    message(FATAL_ERROR "GAMEWIP_CONSUMER_PACKAGE must be one of: ${supported_packages}.")
endif()

# This is intentionally the only find_package() call. It proves that each
# package config discovers every imported target in its transitive interface.
find_package(${GAMEWIP_CONSUMER_PACKAGE} ${GAMEWIP_PACKAGE_VERSION} EXACT CONFIG REQUIRED)

# ------------------------------------------------------------
# Consumer target and focused probes
# ------------------------------------------------------------

add_executable(GameWIPIsolatedConsumer main.cpp ../consumer_probe.cpp ../consumer_probe.h)
# Add focused header probes only for the selected package so every installed
# target is checked independently.
if(GAMEWIP_CONSUMER_PACKAGE STREQUAL "Logger")
    target_sources(
        GameWIPIsolatedConsumer
        PRIVATE logger_config.cpp logger_logging.cpp logger_macros.cpp logger_message_format.cpp logger_record.cpp logger_reports.cpp logger_types.cpp
    )
elseif(GAMEWIP_CONSUMER_PACKAGE STREQUAL "Terminal")
    target_sources(GameWIPIsolatedConsumer PRIVATE terminal_style.cpp)
elseif(GAMEWIP_CONSUMER_PACKAGE STREQUAL "Action")
    target_sources(GameWIPIsolatedConsumer PRIVATE action_api.cpp)
elseif(GAMEWIP_CONSUMER_PACKAGE STREQUAL "WindowManager")
    target_sources(GameWIPIsolatedConsumer PRIVATE window_manager_api.cpp)
elseif(GAMEWIP_CONSUMER_PACKAGE STREQUAL "Desktop")
    target_sources(
        GameWIPIsolatedConsumer
        PRIVATE
            desktop_accessibility.cpp
            desktop_child_surface.cpp
            desktop_clipboard.cpp
            desktop_cursor.cpp
            desktop_data_transfer.cpp
            desktop_description.cpp
            desktop_dialogs.cpp
            desktop_display.cpp
            desktop_display_info.cpp
            desktop_drag_drop.cpp
            desktop_events.cpp
            desktop_icon_types.cpp
            desktop_renderer_bridge.cpp
            desktop_shell.cpp
            desktop_shell_jump_lists.cpp
            desktop_shell_notifications.cpp
            desktop_shell_registration.cpp
            desktop_shell_taskbar.cpp
            desktop_shell_tray.cpp
            desktop_shell_types.cpp
            desktop_types.cpp
            desktop_window.cpp
    )
    add_subdirectory(platform)
elseif(GAMEWIP_CONSUMER_PACKAGE STREQUAL "TestSupport")
    target_sources(
        GameWIPIsolatedConsumer
        PRIVATE test_support_files.cpp test_support_process.cpp test_support_reporting.cpp test_support_stress.cpp test_support_types.cpp
    )
endif()

target_compile_features(GameWIPIsolatedConsumer PRIVATE cxx_std_23)
target_compile_definitions(GameWIPIsolatedConsumer PRIVATE "GAMEWIP_CONSUMER_${GAMEWIP_CONSUMER_PACKAGE}=1")
target_link_libraries(GameWIPIsolatedConsumer PRIVATE "GameWIP::${GAMEWIP_CONSUMER_PACKAGE}")

if(GAMEWIP_CONSUMER_PACKAGE STREQUAL "Assert" AND NOT GAMEWIP_ASSERT_INTERFACE_ONLY)
    gamewip_attach_application_manifest(TARGET GameWIPIsolatedConsumer COMMON_CONTROLS_V6)
elseif(GAMEWIP_CONSUMER_PACKAGE STREQUAL "Desktop")
    gamewip_attach_application_manifest(TARGET GameWIPIsolatedConsumer COMMON_CONTROLS_V6 PER_MONITOR_V2)
elseif(GAMEWIP_CONSUMER_PACKAGE STREQUAL "WindowManager")
    gamewip_attach_application_manifest(TARGET GameWIPIsolatedConsumer COMMON_CONTROLS_V6 PER_MONITOR_V2)
endif()

# ------------------------------------------------------------
# Optional instrumentation
# ------------------------------------------------------------

if(GAMEWIP_CONSUMER_LINK_COVERAGE)
    target_link_options(GameWIPIsolatedConsumer PRIVATE --coverage)
endif()

if(GAMEWIP_CONSUMER_ENABLE_ADDRESS_SANITIZER)
    target_compile_options(GameWIPIsolatedConsumer PRIVATE -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(GameWIPIsolatedConsumer PRIVATE -fsanitize=address)
endif()

if(GAMEWIP_CONSUMER_ENABLE_UNDEFINED_BEHAVIOR_SANITIZER)
    target_compile_options(
        GameWIPIsolatedConsumer
        PRIVATE -fsanitize=undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -fno-sanitize-merge
    )
    target_link_options(GameWIPIsolatedConsumer PRIVATE -fsanitize=undefined)
endif()
