include(GNUInstallDirs)

if(NOT COMMAND gamewip_generate_export_header)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPVisibility.cmake")
endif()

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

set(ACTION_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${ACTION_GENERATED_INCLUDE_DIR}/action")

add_library(Action SHARED)
add_library(GameWIP::Action ALIAS Action)

gamewip_generate_export_header(
    TARGET Action
    OUTPUT "${ACTION_GENERATED_INCLUDE_DIR}/action/action_export.h"
    EXPORT_MACRO ACTION_EXPORT
    BUILD_DEFINE ACTION_BUILDING_DLL
)

# Keep installed headers and generated API docs on the same inventory.
set(ACTION_PUBLIC_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/action.h" "${CMAKE_CURRENT_SOURCE_DIR}/types.h")

add_subdirectory(core)
add_subdirectory(internal)

target_sources(
    Action
    PUBLIC
        FILE_SET public_headers
            TYPE HEADERS
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.." "${ACTION_GENERATED_INCLUDE_DIR}"
            FILES ${ACTION_PUBLIC_HEADERS} "${ACTION_GENERATED_INCLUDE_DIR}/action/action_export.h"
)

target_include_directories(
    Action
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
        $<BUILD_INTERFACE:${ACTION_GENERATED_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(Action PUBLIC cxx_std_23)
target_link_libraries(Action PUBLIC GameWIP::Input GameWIP::Status)

set_target_properties(
    Action
    PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        POSITION_INDEPENDENT_CODE ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_library)
    gamewip_register_doxygen_library(
        NAME Action
        PAGE_ID action_library
        PUBLIC_HEADERS ${ACTION_PUBLIC_HEADERS}
        DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs"
    )
endif()

install(
    TARGETS Action
    EXPORT ActionTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

gamewip_install_package(TARGET Action CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ActionConfig.cmake.in")
