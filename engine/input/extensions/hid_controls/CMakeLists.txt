include(GNUInstallDirs)

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

add_library(InputHidControls STATIC decoder.cpp)
add_library(GameWIP::InputHidControls ALIAS InputHidControls)
add_subdirectory(internal)

target_sources(
    InputHidControls
    PUBLIC FILE_SET public_headers TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../../.." FILES "${CMAKE_CURRENT_SOURCE_DIR}/decoder.h"
)
target_include_directories(
    InputHidControls
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../..> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(InputHidControls PUBLIC cxx_std_23)
target_link_libraries(InputHidControls PUBLIC GameWIP::Input)
set_target_properties(InputHidControls PROPERTIES POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_inputs)
    gamewip_register_doxygen_inputs("${CMAKE_CURRENT_SOURCE_DIR}/decoder.h")
endif()

install(
    TARGETS InputHidControls
    EXPORT InputHidControlsTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

gamewip_install_package(TARGET InputHidControls CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/InputHidControlsConfig.cmake.in")

gamewip_register_input_extension(
    NAME HidControls
    TARGET InputHidControls
    HEADER "input/extensions/hid_controls/decoder.h"
    ENTRY_POINT "GameWIP::Input::Extensions::HidControls::addTo"
)
