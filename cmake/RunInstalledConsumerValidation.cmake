# Installs GameWIP and validates clean consumers across supported package boundaries.

# ------------------------------------------------------------
# Validate inputs and install the package
# ------------------------------------------------------------

foreach(
    required_variable
    IN
    ITEMS
        PROJECT_BUILD_DIR
        PROJECT_SOURCE_DIR
        INSTALL_PREFIX
        INSTALL_LIBDIR
        CONSUMER_SOURCE_DIR
        CONSUMER_BUILD_DIR
        GENERATOR
        MAKE_PROGRAM
        RC_COMPILER
        BUILD_TYPE
        PACKAGE_VERSION
        GAMEWIP_CMAKE_MINIMUM_VERSION
        MULTI_CONFIG
        CXX_COMPILER
        CXX_FLAGS
        COVERAGE_ENABLED
        ADDRESS_SANITIZER_ENABLED
        UNDEFINED_BEHAVIOR_SANITIZER_ENABLED
        EXECUTABLE_SUFFIX
        RUN_RUNTIME_PROBE
        INPUT_EXTENSIONS_ENABLED
        INPUT_DESKTOP_ENABLED
        WIN32_SUPPORT_ENABLED
)
    if(NOT DEFINED ${required_variable})
        message(FATAL_ERROR "${required_variable} is required for installed-consumer validation.")
    endif()
endforeach()

file(REMOVE_RECURSE "${INSTALL_PREFIX}" "${CONSUMER_BUILD_DIR}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" --install "${PROJECT_BUILD_DIR}" --prefix "${INSTALL_PREFIX}" --config "${BUILD_TYPE}"
    RESULT_VARIABLE install_result
    OUTPUT_VARIABLE install_output
    ERROR_VARIABLE install_error
)
if(NOT install_result EQUAL 0)
    message(FATAL_ERROR "GameWIP package installation failed.\n${install_output}\n${install_error}")
endif()

# Repeat the independent-directory probes using only the installed helper and
# templates, so source-tree paths cannot accidentally make package tests pass.
execute_process(
    COMMAND
        "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DWORK_DIR=${CONSUMER_BUILD_DIR}/application-manifests"
        "-DMODULE_DIR=${INSTALL_PREFIX}/${INSTALL_LIBDIR}/cmake/GameWIPApplication" "-DGENERATOR=${GENERATOR}" "-DMAKE_PROGRAM=${MAKE_PROGRAM}"
        "-DRC_COMPILER=${RC_COMPILER}" "-DCXX_COMPILER=${CXX_COMPILER}" "-DCXX_FLAGS=${CXX_FLAGS}" "-DBUILD_TYPE=${BUILD_TYPE}"
        "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${GAMEWIP_CMAKE_MINIMUM_VERSION}" "-DRUN_RUNTIME_PROBE=${RUN_RUNTIME_PROBE}" -P
        "${PROJECT_SOURCE_DIR}/cmake/TestGameWIPApplication.cmake"
    RESULT_VARIABLE manifest_result
    OUTPUT_VARIABLE manifest_output
    ERROR_VARIABLE manifest_error
)
if(NOT manifest_result EQUAL 0)
    message(FATAL_ERROR "Installed application manifest validation failed.\n${manifest_output}\n${manifest_error}")
endif()

# ------------------------------------------------------------
# Verify the installed header set
# ------------------------------------------------------------

set(expected_gamewip_headers
    debug/assert/assert.h
    debug/assert/assert_export.h
    hid/builder.h
    hid/descriptor.h
    hid/device.h
    hid/hid.h
    hid/report.h
    hid/types.h
    hid/usage.h
    hid/version.h
    filesystem/directory.h
    filesystem/entry.h
    filesystem/file.h
    filesystem/file_types.h
    filesystem/filesystem.h
    filesystem/path.h
    io/memory.h
    io/io.h
    io/stream.h
    io/transfer.h
    status/format.h
    status/result.h
    status/status.h
    logger/config.h
    logger/detail/log_templates.h
    logger/detail/report_templates.h
    logger/detail/formatting.h
    logger/detail/layout_template.h
    logger/logger.h
    logger/message_format.h
    logger/logger_export.h
    logger/logger_macros.h
    logger/logging.h
    logger/record.h
    logger/reports.h
    logger/types.h
    terminal/input.h
    terminal/output.h
    terminal/output_types.h
    terminal/session.h
    terminal/style.h
    terminal/terminal.h
    terminal/terminal_export.h
    terminal/types.h
    test_support/files.h
    test_support/process.h
    test_support/reporting.h
    test_support/stress.h
    test_support/test_support.h
    test_support/types.h
    unicode/unicode.h
    unicode/strings.h
    desktop/window/child_surface.h
    desktop/accessibility.h
    desktop/accessibility/actions.h
    desktop/accessibility/collections.h
    desktop/accessibility/facade.h
    desktop/accessibility/geometry.h
    desktop/accessibility/identity.h
    desktop/accessibility/relations.h
    desktop/accessibility/snapshot.h
    desktop/accessibility/snapshot_types.h
    desktop/accessibility/text.h
    desktop/accessibility/types.h
    desktop/transfer/clipboard.h
    desktop/window/cursor.h
    desktop/transfer/types.h
    desktop/window/description.h
    desktop/dialogs.h
    desktop/display.h
    desktop/display/info.h
    desktop/transfer/drag_drop.h
    desktop/window/events.h
    desktop/window/icon_types.h
    desktop/native/win32.h
    desktop/window/renderer_bridge.h
    desktop/shell.h
    desktop/shell/jump_lists.h
    desktop/shell/notifications.h
    desktop/shell/registration.h
    desktop/shell/taskbar.h
    desktop/shell/tray.h
    desktop/shell/types.h
    desktop/types.h
    desktop/window.h
    desktop/desktop_export.h
    input/frame.h
    input/decoder.h
    input/input.h
    input/input_export.h
    input/query.h
    input/standard.h
    input/synthetic.h
    input/system.h
    input/types.h
    input/value.h
    action/action.h
    action/types.h
    action/action_export.h
    window_manager/window_manager.h
    window_manager/window_manager_export.h
)
list(SORT expected_gamewip_headers)
if(INPUT_DESKTOP_ENABLED)
    list(APPEND expected_gamewip_headers input/desktop/attachment.h input/desktop/input_desktop_export.h)
    list(SORT expected_gamewip_headers)
endif()
if(WIN32_SUPPORT_ENABLED)
    list(APPEND expected_gamewip_headers hid/win32/raw_input_decoder.h win32_support/handle.h win32_support/unicode.h)
    list(SORT expected_gamewip_headers)
endif()
if(INPUT_EXTENSIONS_ENABLED)
    list(APPEND expected_gamewip_headers input/extensions/dualsense/decoder.h)
    list(APPEND expected_gamewip_headers input/extensions/digitizer/decoder.h)
    list(APPEND expected_gamewip_headers input/extensions/hid_controls/decoder.h)
    list(SORT expected_gamewip_headers)
endif()

file(GLOB_RECURSE installed_gamewip_headers RELATIVE "${INSTALL_PREFIX}/include" "${INSTALL_PREFIX}/include/*")
list(FILTER installed_gamewip_headers EXCLUDE REGEX "^tracy/")
list(SORT installed_gamewip_headers)

set(unexpected_headers ${installed_gamewip_headers})
list(REMOVE_ITEM unexpected_headers ${expected_gamewip_headers})

set(missing_headers ${expected_gamewip_headers})
list(REMOVE_ITEM missing_headers ${installed_gamewip_headers})

if(unexpected_headers OR missing_headers)
    string(JOIN "\n  " unexpected_text ${unexpected_headers})
    string(JOIN "\n  " missing_text ${missing_headers})

    message(
        FATAL_ERROR
        "Installed GameWIP headers differ from the public allowlist.\n"
        "Unexpected:\n  ${unexpected_text}\n"
        "Missing:\n  ${missing_text}"
    )
endif()

# ------------------------------------------------------------
# Configure and run installed consumers
# ------------------------------------------------------------

cmake_path(GET CXX_COMPILER PARENT_PATH compiler_runtime_directory)
set(runtime_path "${INSTALL_PREFIX}/bin;${compiler_runtime_directory};$ENV{PATH}")
cmake_path(CONVERT "${runtime_path}" TO_NATIVE_PATH_LIST native_runtime_path)

function(
    run_installed_consumer
    source_dir
    build_dir
    executable_name
    package_name
    prefix_path
)
    file(REMOVE_RECURSE "${build_dir}")

    set(package_prefix_path)
    foreach(prefix IN LISTS prefix_path)
        list(APPEND package_prefix_path "${prefix}" "${prefix}/${INSTALL_LIBDIR}/cmake")
    endforeach()

    # Configure the consumer with the requested package roots and build options.
    string(REPLACE ";" "\\;" escaped_prefix_path "${package_prefix_path}")

    set(configure_command
        "${CMAKE_COMMAND}"
        -S
        "${source_dir}"
        -B
        "${build_dir}"
        -G
        "${GENERATOR}"
        "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}"
        "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
        "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}"
        "-DCMAKE_PREFIX_PATH=${escaped_prefix_path}"
        "-DGAMEWIP_PACKAGE_VERSION=${PACKAGE_VERSION}"
        "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${GAMEWIP_CMAKE_MINIMUM_VERSION}"
        "-DGAMEWIP_CONSUMER_LINK_COVERAGE=${COVERAGE_ENABLED}"
        "-DGAMEWIP_CONSUMER_ENABLE_ADDRESS_SANITIZER=${ADDRESS_SANITIZER_ENABLED}"
        "-DGAMEWIP_CONSUMER_ENABLE_UNDEFINED_BEHAVIOR_SANITIZER=${UNDEFINED_BEHAVIOR_SANITIZER_ENABLED}"
        "-DGAMEWIP_INPUT_EXTENSIONS_ENABLED=${INPUT_EXTENSIONS_ENABLED}"
        "-DGAMEWIP_INPUT_DESKTOP_ENABLED=${INPUT_DESKTOP_ENABLED}"
    )
    if(RC_COMPILER)
        list(APPEND configure_command "-DCMAKE_RC_COMPILER=${RC_COMPILER}")
    endif()
    if(NOT MULTI_CONFIG)
        list(APPEND configure_command "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")
    endif()

    if(package_name)
        list(APPEND configure_command "-DGAMEWIP_CONSUMER_PACKAGE=${package_name}")
    endif()

    execute_process(COMMAND ${configure_command} RESULT_VARIABLE configure_result OUTPUT_VARIABLE configure_output ERROR_VARIABLE configure_error)
    if(NOT configure_result EQUAL 0)
        message(FATAL_ERROR "Installed ${package_name} consumer configuration failed.\n" "${configure_output}\n${configure_error}")
    endif()

    # Build and run the installed consumer.
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${build_dir}" --config "${BUILD_TYPE}" --parallel 2
        RESULT_VARIABLE build_result
        OUTPUT_VARIABLE build_output
        ERROR_VARIABLE build_error
    )
    if(NOT build_result EQUAL 0)
        message(FATAL_ERROR "Installed ${package_name} consumer build failed.\n${build_output}\n${build_error}")
    endif()

    if(MULTI_CONFIG)
        set(consumer_executable "${build_dir}/${BUILD_TYPE}/${executable_name}${EXECUTABLE_SUFFIX}")
    else()
        set(consumer_executable "${build_dir}/${executable_name}${EXECUTABLE_SUFFIX}")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "PATH=${native_runtime_path}" "${consumer_executable}"
        RESULT_VARIABLE run_result
        OUTPUT_VARIABLE run_output
        ERROR_VARIABLE run_error
    )
    if(NOT run_result EQUAL 0)
        message(FATAL_ERROR "Installed ${package_name} consumer execution failed.\n${run_output}\n${run_error}")
    endif()
endfunction()

run_installed_consumer("${CONSUMER_SOURCE_DIR}" "${CONSUMER_BUILD_DIR}/combined" GameWIPInstalledConsumer "combined" "${INSTALL_PREFIX}")

include("${CONSUMER_SOURCE_DIR}/packages.cmake")
gamewip_consumer_packages(installed_consumer_packages "${INPUT_DESKTOP_ENABLED}" "${INPUT_EXTENSIONS_ENABLED}" "${WIN32_SUPPORT_ENABLED}")

foreach(package_name IN LISTS installed_consumer_packages)
    string(TOLOWER "${package_name}" package_directory)
    run_installed_consumer(
        "${CONSUMER_SOURCE_DIR}/isolated"
        "${CONSUMER_BUILD_DIR}/isolated-${package_directory}"
        GameWIPIsolatedConsumer
        "${package_name}"
        "${INSTALL_PREFIX}"
    )
endforeach()

# Assert must retain its own package prefix while its dependencies
# are discovered from a separate installation root on every supported CMake.
set(assert_prefix "${CONSUMER_BUILD_DIR}/assert-prefix")
file(REMOVE_RECURSE "${assert_prefix}")
file(MAKE_DIRECTORY "${assert_prefix}/include/debug" "${assert_prefix}/${INSTALL_LIBDIR}/cmake" "${assert_prefix}/bin")
file(COPY "${INSTALL_PREFIX}/include/debug/assert" DESTINATION "${assert_prefix}/include/debug")
file(COPY "${INSTALL_PREFIX}/${INSTALL_LIBDIR}/cmake/Assert" DESTINATION "${assert_prefix}/${INSTALL_LIBDIR}/cmake")
file(GLOB assert_link_files "${INSTALL_PREFIX}/${INSTALL_LIBDIR}/*Assert*")
if(assert_link_files)
    file(COPY ${assert_link_files} DESTINATION "${assert_prefix}/${INSTALL_LIBDIR}")
endif()
file(GLOB assert_runtime_files "${INSTALL_PREFIX}/bin/*Assert*")
if(assert_runtime_files)
    file(COPY ${assert_runtime_files} DESTINATION "${assert_prefix}/bin")
endif()

set(split_prefix_path "${assert_prefix};${INSTALL_PREFIX}")
run_installed_consumer(
    "${CONSUMER_SOURCE_DIR}/isolated"
    "${CONSUMER_BUILD_DIR}/split-prefix-assert"
    GameWIPIsolatedConsumer
    Assert
    "${split_prefix_path}"
)
