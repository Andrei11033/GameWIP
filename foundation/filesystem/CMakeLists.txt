# FileSystem adapts portable path and file operations to the selected platform
# while keeping its public contracts independent of native handle types.
include(GNUInstallDirs)

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

# ------------------------------------------------------------
# Configuration, target, and source ownership
# ------------------------------------------------------------

option(FILESYSTEM_ENABLE_TEST_HOOKS "Enable FileSystem internal test hooks" OFF)

if(NOT COMMAND gamewip_add_platform_backend)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
    gamewip_resolve_platform_id(GAMEWIP_PLATFORM_ID)
endif()

add_library(FileSystem STATIC)
add_library(GameWIP::FileSystem ALIAS FileSystem)

target_sources(
    FileSystem
    PUBLIC
        FILE_SET public_headers
            TYPE HEADERS
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.."
            FILES
                "${CMAKE_CURRENT_SOURCE_DIR}/path.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/entry.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/file.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/file_types.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/directory.h"
                "${CMAKE_CURRENT_SOURCE_DIR}/filesystem.h"
)

add_subdirectory(core)
add_subdirectory(internal)
add_subdirectory(platform)

# ------------------------------------------------------------
# Compile, test-hook, and dependency contracts
# ------------------------------------------------------------

target_include_directories(FileSystem PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

target_compile_features(FileSystem PUBLIC cxx_std_23)
target_compile_definitions(
    FileSystem
    PRIVATE FILESYSTEM_INTERNAL_TEST_HOOKS=$<BOOL:${FILESYSTEM_ENABLE_TEST_HOOKS}>
    INTERFACE $<BUILD_INTERFACE:FILESYSTEM_INTERNAL_TEST_HOOKS=$<BOOL:${FILESYSTEM_ENABLE_TEST_HOOKS}>>
)

target_link_libraries(FileSystem PUBLIC Status IO PRIVATE Unicode $<BUILD_INTERFACE:GameWIPBase>)
if(WIN32)
    target_link_libraries(FileSystem PRIVATE $<BUILD_INTERFACE:GameWIP::Win32Support>)
endif()

set_target_properties(FileSystem PROPERTIES POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# ------------------------------------------------------------
# Documentation and installation
# ------------------------------------------------------------

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_library)
    gamewip_register_doxygen_library(
        NAME FileSystem
        PAGE_ID filesystem
        PUBLIC_HEADERS
            "${CMAKE_CURRENT_SOURCE_DIR}/path.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/entry.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/file.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/file_types.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/directory.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/filesystem.h"
        DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs"
    )
endif()

install(
    TARGETS FileSystem
    EXPORT FileSystemTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    FILE_SET public_headers DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

gamewip_install_package(TARGET FileSystem CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FileSystemConfig.cmake.in")
