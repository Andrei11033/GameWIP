# HIDDevice owns operating-system enumeration and report transport.
include(GNUInstallDirs)
find_package(Threads REQUIRED)

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

if(NOT COMMAND gamewip_add_platform_backend)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
    gamewip_resolve_platform_id(GAMEWIP_PLATFORM_ID)
endif()

# ------------------------------------------------------------
# Target and public headers
# ------------------------------------------------------------

add_library(HIDDevice STATIC)
add_library(GameWIP::HIDDevice ALIAS HIDDevice)

target_sources(
    HIDDevice
    PUBLIC FILE_SET public_headers TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../.." FILES "${CMAKE_CURRENT_SOURCE_DIR}/../device.h"
)
if(WIN32)
    target_sources(HIDDevice PUBLIC FILE_SET public_headers FILES "${CMAKE_CURRENT_SOURCE_DIR}/../win32/raw_input_decoder.h")
endif()

add_subdirectory(core)
add_subdirectory(internal)
add_subdirectory(platform)

# ------------------------------------------------------------
# Compile and dependency contracts
# ------------------------------------------------------------

target_include_directories(HIDDevice PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../..> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(HIDDevice PUBLIC cxx_std_23)
target_link_libraries(HIDDevice PUBLIC GameWIP::HID PRIVATE Threads::Threads $<BUILD_INTERFACE:GameWIP::Base>)

set_target_properties(HIDDevice PROPERTIES POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# ------------------------------------------------------------
# Documentation and installation
# ------------------------------------------------------------

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_library)
    set(hid_device_public_headers "${CMAKE_CURRENT_SOURCE_DIR}/../device.h")
    if(WIN32)
        list(APPEND hid_device_public_headers "${CMAKE_CURRENT_SOURCE_DIR}/../win32/raw_input_decoder.h")
    endif()
    gamewip_register_doxygen_library(
        NAME HIDDevice
        PAGE_ID hid_device
        PUBLIC_HEADERS ${hid_device_public_headers}
        DOCS "${CMAKE_CURRENT_SOURCE_DIR}/../docs"
    )
endif()

install(
    TARGETS HIDDevice
    EXPORT HIDDeviceTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

gamewip_install_package(TARGET HIDDevice CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/HIDDeviceConfig.cmake.in")
