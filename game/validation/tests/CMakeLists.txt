# Correctness-test modules, installed consumer checks, and export validation.

# ------------------------------------------------------------
# Shared test modules
# ------------------------------------------------------------

# The shared object library contains registration and runner code used by both test processes.
add_library(GameWIPTestModules OBJECT registry.cpp runner.cpp)
add_subdirectory(internal)
target_compile_features(GameWIPTestModules PUBLIC cxx_std_23)
target_include_directories(GameWIPTestModules PUBLIC "${PROJECT_SOURCE_DIR}/game")
target_link_libraries(GameWIPTestModules PUBLIC GameWIPValidationProcess PRIVATE Terminal TestSupport)

if(GAMEWIP_BUILD_TESTS)
    # Keep the consumer matrix in parity with the packages configured for installation.
    include("${PROJECT_SOURCE_DIR}/game/validation/installed_consumer/packages.cmake")
    if(TARGET GameWIP::InputDesktop)
        set(_consumer_input_desktop ON)
    else()
        set(_consumer_input_desktop OFF)
    endif()
    if(TARGET GameWIP::Win32Support)
        set(_consumer_win32_support ON)
    else()
        set(_consumer_win32_support OFF)
    endif()
    gamewip_consumer_packages(_consumer_packages "${_consumer_input_desktop}" "${GAMEWIP_BUILD_INPUT_EXTENSIONS}" "${_consumer_win32_support}")
    get_property(_installed_packages GLOBAL PROPERTY GAMEWIP_INSTALLED_PACKAGE_TARGETS)
    list(SORT _consumer_packages)
    list(SORT _installed_packages)
    if(NOT _consumer_packages STREQUAL _installed_packages)
        message(FATAL_ERROR "Installed-consumer package matrix differs from registered packages.\nConsumers: ${_consumer_packages}\nPackages: ${_installed_packages}")
    endif()

    # ------------------------------------------------------------
    # Standalone correctness-test process
    # ------------------------------------------------------------

    # The standalone executable exposes focused module selection to developers and CTest.
    add_executable(GameWIPTests standalone_main.cpp)
    target_compile_features(GameWIPTests PRIVATE cxx_std_23)
    # Package validation installs every enabled extension, including those without a dedicated test module.
    target_link_libraries(GameWIPTests PRIVATE GameWIPTestModules GameWIP::InputExtensions)
    gamewip_attach_application_manifest(TARGET GameWIPTests COMMON_CONTROLS_V6 PER_MONITOR_V2)
    set_target_properties(GameWIPTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    gamewip_copy_runtime_dependencies(GameWIPTests)
    gamewip_add_runtime_dependencies_validation(GameWIPTests)

    # Help output is a cheap smoke test that also protects the public command-line contract.
    add_test(NAME validation.tests.help COMMAND "$<TARGET_FILE:GameWIPTests>" --help)
    set_tests_properties(
        validation.tests.help
        PROPERTIES LABELS "validation" PASS_REGULAR_EXPRESSION "Usage:;--test-module=<name>;Registered modules:" TIMEOUT 60
    )

    add_test(
        NAME validation.packages.installed_consumer
        COMMAND
            ${CMAKE_COMMAND} "-DPROJECT_BUILD_DIR=${CMAKE_BINARY_DIR}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DINSTALL_PREFIX=${CMAKE_BINARY_DIR}/installed-consumer/prefix"
            "-DCONSUMER_SOURCE_DIR=${PROJECT_SOURCE_DIR}/game/validation/installed_consumer"
            "-DCONSUMER_BUILD_DIR=${CMAKE_BINARY_DIR}/installed-consumer/build" "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" "-DRC_COMPILER=${CMAKE_RC_COMPILER}" "-DBUILD_TYPE=$<CONFIG>"
            "-DPACKAGE_VERSION=${PROJECT_VERSION}" "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${CMAKE_MINIMUM_REQUIRED_VERSION}"
            "-DMULTI_CONFIG=$<BOOL:${CMAKE_CONFIGURATION_TYPES}>" "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}" "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
            "-DCOVERAGE_ENABLED=${GAMEWIP_ENABLE_COVERAGE}" "-DADDRESS_SANITIZER_ENABLED=${GAMEWIP_ENABLE_ADDRESS_SANITIZER}"
            "-DUNDEFINED_BEHAVIOR_SANITIZER_ENABLED=${GAMEWIP_ENABLE_UNDEFINED_BEHAVIOR_SANITIZER}" "-DINSTALL_LIBDIR=${CMAKE_INSTALL_LIBDIR}"
            "-DINPUT_EXTENSIONS_ENABLED=$<BOOL:${GAMEWIP_BUILD_INPUT_EXTENSIONS}>" "-DINPUT_DESKTOP_ENABLED=$<TARGET_EXISTS:GameWIP::InputDesktop>"
            "-DWIN32_SUPPORT_ENABLED=$<TARGET_EXISTS:GameWIP::Win32Support>"
            "-DEXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}" "-DRUN_RUNTIME_PROBE=$<BOOL:${GAMEWIP_VALIDATION_RUN_RUNTIME_PROBE}>" -P
            "${PROJECT_SOURCE_DIR}/cmake/RunInstalledConsumerValidation.cmake"
    )
    set_tests_properties(
        validation.packages.installed_consumer
        PROPERTIES LABELS "validation;packages" RUN_SERIAL TRUE TIMEOUT 600
    )

    add_test(
        NAME validation.packages.registry
        COMMAND "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" -P "${PROJECT_SOURCE_DIR}/cmake/TestInstalledConsumerPackages.cmake"
    )
    set_tests_properties(validation.packages.registry PROPERTIES LABELS "validation;packages" TIMEOUT 60)

    # ------------------------------------------------------------
    # Exported ABI checks
    # ------------------------------------------------------------

    # Export checks keep installed libraries from accidentally exposing private implementation symbols.
    add_test(
        NAME validation.packages.assert_interface
        COMMAND
            ${CMAKE_COMMAND} "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DWORK_DIR=${CMAKE_BINARY_DIR}/assert-interface-consumer"
            "-DCONSUMER_SOURCE_DIR=${PROJECT_SOURCE_DIR}/game/validation/installed_consumer/isolated" "-DGENERATOR=${CMAKE_GENERATOR}"
            "-DMAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}" "-DRC_COMPILER=${CMAKE_RC_COMPILER}" "-DBUILD_TYPE=$<CONFIG>"
            "-DPACKAGE_VERSION=${PROJECT_VERSION}" "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${CMAKE_MINIMUM_REQUIRED_VERSION}"
            "-DMULTI_CONFIG=$<BOOL:${CMAKE_CONFIGURATION_TYPES}>" "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}" "-DCXX_FLAGS=${CMAKE_CXX_FLAGS}"
            "-DEXECUTABLE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}" -P "${PROJECT_SOURCE_DIR}/cmake/RunAssertInterfaceConsumerValidation.cmake"
    )
    set_tests_properties(
        validation.packages.assert_interface
        PROPERTIES LABELS "validation;packages" RUN_SERIAL TRUE TIMEOUT 300
    )

    function(gamewip_add_export_validation library allowlist allow_test_hooks)
        add_test(
            NAME "validation.exports.${library}"
            COMMAND
                ${CMAKE_COMMAND} "-DNM=${CMAKE_NM}" "-DLIBRARY_FILE=$<TARGET_LINKER_FILE:${library}>"
                "-DALLOWLIST_FILE=${PROJECT_SOURCE_DIR}/cmake/export_allowlists/${allowlist}" "-DALLOW_TEST_HOOKS=${allow_test_hooks}" -P
                "${PROJECT_SOURCE_DIR}/cmake/ValidateExportedSymbols.cmake"
        )
        set_tests_properties("validation.exports.${library}" PROPERTIES LABELS "validation;exports" TIMEOUT 120)
    endfunction()

    gamewip_add_export_validation(Terminal terminal.txt "${TERMINAL_ENABLE_TEST_HOOKS}")
    gamewip_add_export_validation(Desktop desktop.txt "${DESKTOP_ENABLE_TEST_HOOKS}")
    gamewip_add_export_validation(Input input.txt FALSE)
    gamewip_add_export_validation(Action action.txt FALSE)
    gamewip_add_export_validation(WindowManager window_manager.txt "${GAMEWIP_TESTS_REQUIRED}")
    if(TARGET InputDesktop)
        gamewip_add_export_validation(InputDesktop input_desktop.txt FALSE)
    endif()
    gamewip_add_export_validation(Logger logger.txt "${LOGGER_ENABLE_TEST_HOOKS}")
    get_target_property(assert_target_type Assert TYPE)
    if(NOT assert_target_type STREQUAL "INTERFACE_LIBRARY")
        gamewip_add_export_validation(Assert assert.txt "${ASSERT_ENABLE_TEST_HOOKS}")
    endif()
endif()

gamewip_add_validation_module_directories("${CMAKE_CURRENT_SOURCE_DIR}")
add_subdirectory(platform)
