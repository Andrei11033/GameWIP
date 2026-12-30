# Verifies that the executable reports deterministic failures from its Runtime startup paths.

if(NOT DEFINED EXECUTABLE)
    message(
        FATAL_ERROR
        "EXECUTABLE is required for Runtime startup validation."
    )
endif()

function(run_failure_case fault expected_message)
    execute_process(
        COMMAND
            "${CMAKE_COMMAND}" -E env
            "GAMEWIP_TEST_RUNTIME_STARTUP_FAULT=${fault}" "${EXECUTABLE}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
        TIMEOUT 30
    )

    if(NOT result MATCHES "^[0-9]+$" OR result EQUAL 0)
        message(
            FATAL_ERROR
            "Runtime startup fault '${fault}' did not exit with a failure code (${result}).\n${output}\n${error}"
        )
    endif()

    string(REGEX REPLACE "[ \t\r\n]+" " " diagnostic "${output}\n${error}")
    if(NOT diagnostic MATCHES "${expected_message}")
        message(
            FATAL_ERROR
            "Runtime startup fault '${fault}' was not reported as expected.\n${output}\n${error}"
        )
    endif()
    if(diagnostic MATCHES "Runtime started")
        message(
            FATAL_ERROR
            "Runtime startup fault '${fault}' reached the running state.\n${output}\n${error}"
        )
    endif()
endfunction()

run_failure_case(main_window_open "Borderless fullscreen window failed to open")
run_failure_case(main_action_processor "Failed to start Main Action processor")
