# HID owns the portable report descriptor model and report codecs.
include(GNUInstallDirs)

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

# ------------------------------------------------------------
# Target and public headers
# ------------------------------------------------------------

add_library(HID STATIC)
add_library(GameWIP::HID ALIAS HID)

set(HID_PUBLIC_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/builder.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/descriptor.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/hid.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/report.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/types.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/usage.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/version.h"
)

target_sources(HID PUBLIC FILE_SET public_headers TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.." FILES ${HID_PUBLIC_HEADERS})

add_subdirectory(core)
add_subdirectory(internal)
add_subdirectory(device)

# ------------------------------------------------------------
# Compile and dependency contracts
# ------------------------------------------------------------

target_include_directories(HID PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(HID PUBLIC cxx_std_23)
target_link_libraries(HID PUBLIC GameWIP::Status)

set_target_properties(HID PROPERTIES POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# ------------------------------------------------------------
# Documentation and installation
# ------------------------------------------------------------

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_library)
    gamewip_register_doxygen_library(NAME HID PAGE_ID hid PUBLIC_HEADERS ${HID_PUBLIC_HEADERS} DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs")
endif()

install(TARGETS HID EXPORT HIDTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

gamewip_install_package(TARGET HID CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/HIDConfig.cmake.in")
