include(GNUInstallDirs)

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

add_library(InputDigitizer STATIC)
add_library(GameWIP::InputDigitizer ALIAS InputDigitizer)

target_sources(
    InputDigitizer
    PRIVATE decoder.cpp
    PUBLIC FILE_SET public_headers TYPE HEADERS BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../../.." FILES "${CMAKE_CURRENT_SOURCE_DIR}/decoder.h"
)
add_subdirectory(internal)

target_include_directories(
    InputDigitizer
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../..> $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_compile_features(InputDigitizer PUBLIC cxx_std_23)
target_link_libraries(InputDigitizer PUBLIC GameWIP::Input PRIVATE GameWIP::HID)
set_target_properties(InputDigitizer PROPERTIES POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_inputs)
    gamewip_register_doxygen_inputs("${CMAKE_CURRENT_SOURCE_DIR}/decoder.h")
endif()

install(
    TARGETS InputDigitizer
    EXPORT InputDigitizerTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

gamewip_install_package(TARGET InputDigitizer CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/InputDigitizerConfig.cmake.in")

gamewip_register_input_extension(
    NAME Digitizer
    TARGET InputDigitizer
    HEADER "input/extensions/digitizer/decoder.h"
    ENTRY_POINT "GameWIP::Input::Extensions::Digitizer::addTo"
)
