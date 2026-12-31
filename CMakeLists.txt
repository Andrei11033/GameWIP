cmake_minimum_required(VERSION 4.4.4)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameWIPTarget.cmake")
gamewip_prepare_target()

project(GameWIP VERSION 0.1.0 LANGUAGES CXX)
gamewip_update_target_native_architecture()

if(PROJECT_IS_TOP_LEVEL)
    set(gamewip_default_install_prefix "${CMAKE_BINARY_DIR}/install")

    if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
        set(CMAKE_INSTALL_PREFIX "${gamewip_default_install_prefix}" CACHE PATH "GameWIP local install prefix" FORCE)
    endif()
endif()

# ------------------------------------------------------------
# Language and platform prerequisites
# ------------------------------------------------------------

# RC is enabled once at the highest common directory for Windows application
# targets that explicitly attach a process manifest.
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    enable_language(RC)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# ------------------------------------------------------------
# Shared project infrastructure
# ------------------------------------------------------------

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(GameWIPVersion)
include(GameWIPOptions)
include(GameWIPDependencies)
include(GameWIPPlatform)
include(GameWIPPackage)
include(GameWIPRuntimeDependencies)
include(GameWIPValidationModules)
include(GameWIPValidationScope)
include(GameWIPCoverage)
include(GameWIPSanitizers)
include(GameWIPWarnings)
include(GameWIPDocumentation)
include(GameWIPStaticAnalysis)
include(GameWIPApplication)

include(CMakePackageConfigHelpers)
set(GAMEWIP_APPLICATION_PACKAGE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/GameWIPApplication")
set(GAMEWIP_APPLICATION_PACKAGE_CONFIG "${CMAKE_CURRENT_BINARY_DIR}/GameWIPApplicationConfig.cmake")
set(GAMEWIP_APPLICATION_PACKAGE_VERSION "${CMAKE_CURRENT_BINARY_DIR}/GameWIPApplicationConfigVersion.cmake")
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameWIPApplicationConfig.cmake.in"
    "${GAMEWIP_APPLICATION_PACKAGE_CONFIG}"
    INSTALL_DESTINATION "${GAMEWIP_APPLICATION_PACKAGE_DIR}"
)
write_basic_package_version_file("${GAMEWIP_APPLICATION_PACKAGE_VERSION}" VERSION "${PROJECT_VERSION}" COMPATIBILITY ExactVersion)
install(
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GameWIPApplication.cmake"
        "${GAMEWIP_APPLICATION_PACKAGE_CONFIG}"
        "${GAMEWIP_APPLICATION_PACKAGE_VERSION}"
    DESTINATION "${GAMEWIP_APPLICATION_PACKAGE_DIR}"
)
install(
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/platform/win32/application_manifest.manifest.in"
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/platform/win32/application_manifest.rc.in"
    DESTINATION "${GAMEWIP_APPLICATION_PACKAGE_DIR}/platform/win32"
)

gamewip_configure_version()

gamewip_resolve_platform_id(GAMEWIP_PLATFORM_ID)

# ------------------------------------------------------------
# Repository-level validation tests
# ------------------------------------------------------------

if(GAMEWIP_BUILD_TESTS)
    enable_testing()
    add_test(
        NAME validation.version.composition
        COMMAND
            "${CMAKE_COMMAND}" "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${CMAKE_MINIMUM_REQUIRED_VERSION}" -P
            "${PROJECT_SOURCE_DIR}/cmake/TestGameWIPVersion.cmake"
    )
    add_test(
        NAME validation.cmake.requirement_propagation
        COMMAND
            "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${CMAKE_MINIMUM_REQUIRED_VERSION}" -P
            "${PROJECT_SOURCE_DIR}/cmake/ValidateCMakeRequirements.cmake"
    )
    set_tests_properties(validation.version.composition validation.cmake.requirement_propagation PROPERTIES TIMEOUT 120)

    add_test(
        NAME validation.cmake.dependency_publication
        COMMAND
            "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DWORK_DIR=${PROJECT_BINARY_DIR}"
            "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${CMAKE_MINIMUM_REQUIRED_VERSION}" -P
            "${PROJECT_SOURCE_DIR}/cmake/TestGameWIPDependencyPublication.cmake"
    )
    set_tests_properties(validation.cmake.dependency_publication PROPERTIES LABELS "validation;cmake" TIMEOUT 120)

    add_test(
        NAME validation.cmake.sanitizer_scope
        COMMAND
            "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DWORK_DIR=${PROJECT_BINARY_DIR}/sanitizer-scope-tests"
            "-DGENERATOR=${CMAKE_GENERATOR}" "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}" "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${CMAKE_MINIMUM_REQUIRED_VERSION}"
            "-DTEST_ADDRESS=ON" "-DTEST_UNDEFINED=ON" -P
            "${PROJECT_SOURCE_DIR}/cmake/TestGameWIPSanitizerScope.cmake"
    )
    set_tests_properties(validation.cmake.sanitizer_scope PROPERTIES LABELS "validation;cmake" TIMEOUT 120)

    if(WIN32 AND (NOT CMAKE_CROSSCOMPILING OR GAMEWIP_TARGET_NATIVE_ARCHITECTURE))
        set(_gamewip_application_validation_name validation.cmake.application_manifest)
        set(_gamewip_application_runtime_probe ON)
    elseif(WIN32)
        set(_gamewip_application_validation_name validation.cmake.application_manifest)
        set(_gamewip_application_runtime_probe OFF)
    else()
        set(_gamewip_application_validation_name validation.cmake.application_helper)
        set(_gamewip_application_runtime_probe OFF)
    endif()
    add_test(
        NAME ${_gamewip_application_validation_name}
        COMMAND
            "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DWORK_DIR=${PROJECT_BINARY_DIR}/application-manifest-tests"
            "-DMODULE_DIR=${PROJECT_SOURCE_DIR}/cmake" "-DGENERATOR=${CMAKE_GENERATOR}" "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" "-DRC_COMPILER=${CMAKE_RC_COMPILER}" "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}" "-DBUILD_TYPE=$<CONFIG>"
            "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${CMAKE_MINIMUM_REQUIRED_VERSION}" "-DRUN_RUNTIME_PROBE=${_gamewip_application_runtime_probe}" -P
            "${PROJECT_SOURCE_DIR}/cmake/TestGameWIPApplication.cmake"
    )
    set_tests_properties(${_gamewip_application_validation_name} PROPERTIES LABELS "validation;cmake" TIMEOUT 120)
    unset(_gamewip_application_validation_name)
    unset(_gamewip_application_runtime_probe)
endif()

# ------------------------------------------------------------
# Project composition
# ------------------------------------------------------------

add_subdirectory(external)

gamewip_enable_sanitizers()
gamewip_enable_coverage()
gamewip_enable_project_warnings()

add_subdirectory(foundation)
add_subdirectory(tools)
add_subdirectory(engine)
add_subdirectory(game)

gamewip_finalize_validation_scope()

# ------------------------------------------------------------
# Cross-cutting generated targets
# ------------------------------------------------------------

gamewip_create_coverage_target()
gamewip_create_documentation_target()
gamewip_create_static_analysis_targets()
