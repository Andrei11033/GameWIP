include(GNUInstallDirs)

if(NOT COMMAND gamewip_generate_export_header)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPVisibility.cmake")
endif()

if(NOT COMMAND gamewip_install_package)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPackage.cmake")
endif()

set(WINDOW_MANAGER_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${WINDOW_MANAGER_GENERATED_INCLUDE_DIR}/window_manager")

add_library(WindowManager SHARED)
add_library(GameWIP::WindowManager ALIAS WindowManager)

gamewip_generate_export_header(
    TARGET WindowManager
    OUTPUT "${WINDOW_MANAGER_GENERATED_INCLUDE_DIR}/window_manager/window_manager_export.h"
    EXPORT_MACRO WINDOW_MANAGER_EXPORT
    BUILD_DEFINE WINDOW_MANAGER_BUILDING_DLL
)

set(WINDOW_MANAGER_PUBLIC_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/window_manager.h")

target_sources(
    WindowManager
    PUBLIC
        FILE_SET public_headers
            TYPE HEADERS
            BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.." "${WINDOW_MANAGER_GENERATED_INCLUDE_DIR}"
            FILES ${WINDOW_MANAGER_PUBLIC_HEADERS} "${WINDOW_MANAGER_GENERATED_INCLUDE_DIR}/window_manager/window_manager_export.h"
)

target_include_directories(
    WindowManager
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/..>
        $<BUILD_INTERFACE:${WINDOW_MANAGER_GENERATED_INCLUDE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_features(WindowManager PUBLIC cxx_std_23)
target_link_libraries(WindowManager PUBLIC GameWIP::Desktop GameWIP::Input GameWIP::Action GameWIP::Status)
target_compile_definitions(WindowManager PRIVATE WINDOW_MANAGER_INTERNAL_TEST_HOOKS=$<BOOL:${GAMEWIP_TESTS_REQUIRED}>)

set(WINDOW_MANAGER_PACKAGE_HAS_INPUT_DESKTOP FALSE)
if(TARGET GameWIP::InputDesktop)
    target_link_libraries(WindowManager PRIVATE GameWIP::InputDesktop)
    target_compile_definitions(WindowManager PRIVATE WINDOW_MANAGER_HAS_INPUT_DESKTOP=1)
    set(WINDOW_MANAGER_PACKAGE_HAS_INPUT_DESKTOP TRUE)
else()
    target_compile_definitions(WindowManager PRIVATE WINDOW_MANAGER_HAS_INPUT_DESKTOP=0)
endif()

set_target_properties(
    WindowManager
    PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        POSITION_INDEPENDENT_CODE ON
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

add_subdirectory(core)
add_subdirectory(platform)

if(GAMEWIP_BUILD_DOCS AND COMMAND gamewip_register_doxygen_library)
    gamewip_register_doxygen_library(
        NAME WindowManager
        PAGE_ID window_manager_library
        PUBLIC_HEADERS ${WINDOW_MANAGER_PUBLIC_HEADERS}
        DOCS "${CMAKE_CURRENT_SOURCE_DIR}/docs"
    )
endif()

install(
    TARGETS WindowManager
    EXPORT WindowManagerTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    FILE_SET public_headers DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
)

gamewip_install_package(TARGET WindowManager CONFIG_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/WindowManagerConfig.cmake.in")
