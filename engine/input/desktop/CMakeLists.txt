include(GNUInstallDirs)

if(NOT COMMAND gamewip_resolve_platform_id)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
endif()

gamewip_resolve_platform_id(INPUT_DESKTOP_PLATFORM_ID)
set(INPUT_DESKTOP_PLATFORM_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/platform/${INPUT_DESKTOP_PLATFORM_ID}")

# Keep Input usable without Desktop when this platform has no window adapter.
if(NOT EXISTS "${INPUT_DESKTOP_PLATFORM_DIRECTORY}/CMakeLists.txt")
    message(STATUS "Input Desktop attachment is unavailable for '${INPUT_DESKTOP_PLATFORM_ID}'.")
    return()
endif()

if(NOT COMMAND gamewip_generate_export_header)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPVisibility.cmake")
endif()

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

set(INPUT_DESKTOP_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${INPUT_DESKTOP_GENERATED_INCLUDE_DIR}/input/desktop")

add_library(InputDesktop SHARED)
add_library(GameWIP::InputDesktop ALIAS InputDesktop)

gamewip_generate_export_header(
    TARGET InputDesktop
    OUTPUT "${INPUT_DESKTOP_GENERATED_INCLUDE_DIR}/input/desktop/input_desktop_export.h"
    EXPORT_MACRO INPUT_DESKTOP_EXPORT
    BUILD_DEFINE INPUT_DESKTOP_BUILDING_DLL
)

target_sources(
    InputDesktop
    PUBLIC
        FILE_SET public_headers
            TYPE HEADERS
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../.." "${INPUT_DESKTOP_GENERATED_INCLUDE_DIR}"
            FILES "${CMAKE_CURRENT_SOURCE_DIR}/attachment.h" "${INPUT_DESKTOP_GENERATED_INCLUDE_DIR}/input/desktop/input_desktop_export.h"
)

target_include_directories(
    InputDesktop
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../..>
        $<BUILD_INTERFACE:${INPUT_DESKTOP_GENERATED_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(InputDesktop PUBLIC cxx_std_23)
target_link_libraries(InputDesktop PUBLIC GameWIP::Desktop GameWIP::Input)

set_target_properties(
    InputDesktop
    PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        POSITION_INDEPENDENT_CODE ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

add_subdirectory(core)
add_subdirectory(internal)
add_subdirectory(platform)

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_inputs)
    gamewip_register_doxygen_inputs("${CMAKE_CURRENT_SOURCE_DIR}/attachment.h")
endif()

install(
    TARGETS InputDesktop
    EXPORT InputDesktopTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

gamewip_install_package(TARGET InputDesktop CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/InputDesktopConfig.cmake.in")
