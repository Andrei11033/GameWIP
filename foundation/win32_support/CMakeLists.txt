# Shared Windows-only support mechanisms without domain-specific policies.
include(GNUInstallDirs)

add_library(Win32Support STATIC unicode.cpp)
add_library(GameWIP::Win32Support ALIAS Win32Support)
target_sources(
    Win32Support
    PUBLIC FILE_SET public_headers TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.." FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/handle.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/unicode.h"
)
target_include_directories(Win32Support PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_compile_features(Win32Support PUBLIC cxx_std_23)
target_link_libraries(Win32Support PUBLIC GameWIP::UnicodeStrings)
set_target_properties(Win32Support PROPERTIES POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_inputs)
    gamewip_register_doxygen_inputs("${CMAKE_CURRENT_SOURCE_DIR}/handle.h" "${CMAKE_CURRENT_SOURCE_DIR}/unicode.h")
endif()

install(
    TARGETS Win32Support
    EXPORT Win32SupportTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    FILE_SET public_headers DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)
gamewip_install_package(TARGET Win32Support CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/Win32SupportConfig.cmake.in")
