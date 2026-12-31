# Validates a clean consumer against the installed GameWIP package set.

cmake_minimum_required(VERSION "${GAMEWIP_CMAKE_MINIMUM_VERSION}")

project(GameWIPInstalledConsumer LANGUAGES CXX)

if(WIN32)
    enable_language(RC)
endif()

if(NOT DEFINED GAMEWIP_PACKAGE_VERSION)
    message(FATAL_ERROR "GAMEWIP_PACKAGE_VERSION is required.")
endif()

# ------------------------------------------------------------
# Package discovery
# ------------------------------------------------------------

include("${CMAKE_CURRENT_LIST_DIR}/packages.cmake")
gamewip_consumer_packages(consumer_packages "${GAMEWIP_INPUT_DESKTOP_ENABLED}" "${GAMEWIP_INPUT_EXTENSIONS_ENABLED}" "${WIN32}")
foreach(package IN LISTS consumer_packages)
    find_package(${package} ${GAMEWIP_PACKAGE_VERSION} EXACT CONFIG REQUIRED)
endforeach()

# ------------------------------------------------------------
# Consumer target
# ------------------------------------------------------------

add_executable(GameWIPInstalledConsumer main.cpp consumer_probe.cpp consumer_probe.h)
target_compile_features(GameWIPInstalledConsumer PRIVATE cxx_std_23)
target_compile_definitions(GameWIPInstalledConsumer PRIVATE GAMEWIP_CONSUMER_COMBINED=1)
foreach(package IN LISTS consumer_packages)
    target_link_libraries(GameWIPInstalledConsumer PRIVATE "GameWIP::${package}")
endforeach()

if(GAMEWIP_INPUT_EXTENSIONS_ENABLED)
    target_compile_definitions(GameWIPInstalledConsumer PRIVATE GAMEWIP_INPUT_EXTENSIONS_ENABLED=1)
endif()

gamewip_attach_application_manifest(TARGET GameWIPInstalledConsumer COMMON_CONTROLS_V6 PER_MONITOR_V2)

# ------------------------------------------------------------
# Optional instrumentation
# ------------------------------------------------------------

if(GAMEWIP_CONSUMER_LINK_COVERAGE)
    target_link_options(GameWIPInstalledConsumer PRIVATE --coverage)
endif()

if(GAMEWIP_CONSUMER_ENABLE_ADDRESS_SANITIZER)
    target_compile_options(GameWIPInstalledConsumer PRIVATE -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(GameWIPInstalledConsumer PRIVATE -fsanitize=address)
endif()

if(GAMEWIP_CONSUMER_ENABLE_UNDEFINED_BEHAVIOR_SANITIZER)
    target_compile_options(
        GameWIPInstalledConsumer
        PRIVATE -fsanitize=undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -fno-sanitize-merge
    )
    target_link_options(GameWIPInstalledConsumer PRIVATE -fsanitize=undefined)
endif()
