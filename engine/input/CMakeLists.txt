include(GNUInstallDirs)

if(NOT COMMAND gamewip_generate_export_header)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPVisibility.cmake")
endif()

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

if(NOT COMMAND gamewip_add_platform_backend)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
    gamewip_resolve_platform_id(GAMEWIP_PLATFORM_ID)
endif()

set(INPUT_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${INPUT_GENERATED_INCLUDE_DIR}/input")

add_library(Input SHARED)
add_library(GameWIP::Input ALIAS Input)

gamewip_generate_export_header(
    TARGET Input
    OUTPUT "${INPUT_GENERATED_INCLUDE_DIR}/input/input_export.h"
    EXPORT_MACRO INPUT_EXPORT
    BUILD_DEFINE INPUT_BUILDING_DLL
)

# Keep installation and generated API documentation on the same header inventory.
set(INPUT_PUBLIC_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/decoder.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/frame.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/input.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/query.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/standard.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/synthetic.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/system.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/types.h"
)

add_subdirectory(core)
add_subdirectory(backends)
add_subdirectory(internal)
add_subdirectory(platform)
add_subdirectory(desktop)
add_subdirectory(extensions)

target_sources(
    Input
    PUBLIC
        FILE_SET public_headers
            TYPE HEADERS
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.." "${INPUT_GENERATED_INCLUDE_DIR}"
            FILES ${INPUT_PUBLIC_HEADERS} "${INPUT_GENERATED_INCLUDE_DIR}/input/input_export.h"
)

target_include_directories(
    Input
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
        $<BUILD_INTERFACE:${INPUT_GENERATED_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(Input PUBLIC cxx_std_23)
target_link_libraries(Input PUBLIC Status PRIVATE Unicode GameWIP::HIDDevice)
if(GAMEWIP_ENABLE_TRACY)
    target_link_libraries(Input PRIVATE Tracy::TracyClient)
    target_compile_definitions(Input PRIVATE GAMEWIP_INPUT_TRACY_ENABLED=1)
endif()

set_target_properties(
    Input
    PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        POSITION_INDEPENDENT_CODE ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_library)
    gamewip_register_doxygen_library(NAME Input PAGE_ID input_library PUBLIC_HEADERS ${INPUT_PUBLIC_HEADERS} DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs")
endif()

install(
    TARGETS Input
    EXPORT InputTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

gamewip_install_package(TARGET Input CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/InputConfig.cmake.in")
