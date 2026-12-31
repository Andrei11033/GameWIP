cmake_minimum_required(VERSION "${GAMEWIP_CMAKE_MINIMUM_VERSION}")

include("${PROJECT_SOURCE_DIR}/cmake/GameWIPDependencies.cmake")

if(DEFINED FAILURE_CASE)
    gamewip_publish_dependency_source("${TEST_ROOT}/missing" "${TEST_ROOT}/source")
    message(FATAL_ERROR "Publishing a missing source unexpectedly succeeded.")
endif()

string(RANDOM LENGTH 24 ALPHABET 0123456789abcdef _suffix)
set(_test_root "${WORK_DIR}/dependency-publication-${_suffix}")
if(EXISTS "${_test_root}")
    message(FATAL_ERROR "Dependency publication test path already exists: ${_test_root}")
endif()
file(MAKE_DIRECTORY "${_test_root}/staged")
file(WRITE "${_test_root}/staged/version.txt" "first")

# Publish a new source, then replace it with a verified staged tree.
gamewip_publish_dependency_source("${_test_root}/staged" "${_test_root}/source")
file(READ "${_test_root}/source/version.txt" _content)
if(NOT _content STREQUAL "first")
    message(FATAL_ERROR "New dependency source was not published.")
endif()
file(MAKE_DIRECTORY "${_test_root}/staged")
file(WRITE "${_test_root}/staged/version.txt" "second")
gamewip_publish_dependency_source("${_test_root}/staged" "${_test_root}/source")
file(READ "${_test_root}/source/version.txt" _content)
if(NOT _content STREQUAL "second")
    message(FATAL_ERROR "Dependency source was not replaced.")
endif()

# A failed publication must report the error and restore the old tree.
execute_process(
    COMMAND
        "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DTEST_ROOT=${_test_root}"
        "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${GAMEWIP_CMAKE_MINIMUM_VERSION}" "-DFAILURE_CASE=ON" -P "${CMAKE_CURRENT_LIST_FILE}"
    RESULT_VARIABLE _failure_result
    OUTPUT_VARIABLE _failure_output
    ERROR_VARIABLE _failure_error
)
if(_failure_result EQUAL 0 OR NOT _failure_error MATCHES "Could not publish dependency source")
    message(FATAL_ERROR "Missing staged source did not report a publication failure:\n${_failure_output}\n${_failure_error}")
endif()
file(READ "${_test_root}/source/version.txt" _content)
file(GLOB _backups "${_test_root}/source.*.backup")
if(NOT _content STREQUAL "second" OR _backups)
    message(FATAL_ERROR "Failed dependency publication did not restore the previous source.")
endif()

# A failed Git fetch must also preserve an incomplete existing cache entry.
file(MAKE_DIRECTORY "${_test_root}/cache/fetchcontent/tracy-src")
file(WRITE "${_test_root}/cache/fetchcontent/tracy-src/sentinel.txt" "preserve")
file(TO_CMAKE_PATH "${_test_root}/missing-repository" _missing_repository)
file(
    WRITE "${_test_root}/lock.json"
    "{\"dependencies\":{\"tracy\":{\"repository\":\"${_missing_repository}\",\"commit\":\"0000000000000000000000000000000000000000\",\"cacheDirectory\":\"tracy\"}}}"
)
execute_process(
    COMMAND
        "${CMAKE_COMMAND}" "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${GAMEWIP_CMAKE_MINIMUM_VERSION}"
        "-DGAMEWIP_DEPENDENCY_LOCK_FILE=${_test_root}/lock.json" "-DGAMEWIP_DEPENDENCY_CACHE_DIR=${_test_root}/cache" -P
        "${PROJECT_SOURCE_DIR}/cmake/PrepareGameWIPDependencies.cmake"
    RESULT_VARIABLE _fetch_result
    OUTPUT_VARIABLE _fetch_output
    ERROR_VARIABLE _fetch_error
)
if(
    _fetch_result EQUAL 0
    OR NOT _fetch_error MATCHES "Failed to clone repository"
    OR NOT EXISTS "${_test_root}/cache/fetchcontent/tracy-src/sentinel.txt"
)
    message(FATAL_ERROR "Failed Git preparation did not preserve the previous source:\n${_fetch_output}\n${_fetch_error}")
endif()

file(REMOVE_RECURSE "${_test_root}")
message(STATUS "Dependency source publication and rollback passed.")
