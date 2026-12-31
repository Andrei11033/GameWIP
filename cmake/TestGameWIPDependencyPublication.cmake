cmake_minimum_required(VERSION "${GAMEWIP_CMAKE_MINIMUM_VERSION}")

include("${PROJECT_SOURCE_DIR}/cmake/GameWIPDependencies.cmake")

if(DEFINED VALIDATION_CASE)
    if(VALIDATION_CASE STREQUAL "git")
        gamewip_get_dependency(test _repository _commit _cache)
    else()
        gamewip_get_archive_dependency(test _url _hash _cache _archive _validation)
    endif()
    message(FATAL_ERROR "Invalid dependency metadata unexpectedly succeeded.")
endif()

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

# CMake must reject unsafe lock metadata independently of schema validation.
function(expect_invalid_metadata LOCK_CONTENT VALIDATION_KIND EXPECTED_ERROR)
    file(WRITE "${_test_root}/invalid-lock.json" "${LOCK_CONTENT}")
    execute_process(
        COMMAND
            "${CMAKE_COMMAND}" "-DPROJECT_SOURCE_DIR=${PROJECT_SOURCE_DIR}"
            "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${GAMEWIP_CMAKE_MINIMUM_VERSION}"
            "-DGAMEWIP_DEPENDENCY_LOCK_FILE=${_test_root}/invalid-lock.json" "-DVALIDATION_CASE=${VALIDATION_KIND}" -P
            "${CMAKE_CURRENT_LIST_FILE}"
        RESULT_VARIABLE _result
        ERROR_VARIABLE _error
    )
    if(_result EQUAL 0 OR NOT _error MATCHES "${EXPECTED_ERROR}")
        message(FATAL_ERROR "CMake accepted invalid ${VALIDATION_KIND} metadata:\n${_error}")
    endif()
endfunction()

expect_invalid_metadata(
    "{\"dependencies\":{\"test\":{\"repository\":\"repo\",\"commit\":\"bad\",\"cacheDirectory\":\"valid\"}}}"
    git
    "invalid Git metadata"
)
expect_invalid_metadata(
    "{\"dependencies\":{\"test\":{\"repository\":\"repo\",\"commit\":\"0000000000000000000000000000000000000000\",\"cacheDirectory\":\"..\"}}}"
    git
    "invalid cache directory"
)
expect_invalid_metadata(
    "{\"dependencies\":{\"test\":{\"repository\":\"repo\",\"commit\":\"0000000000000000000000000000000000000000\",\"cacheDirectory\":123}}}"
    git
    "cacheDirectory.*must be a string"
)
string(REPEAT "a" 128 _valid_hash)
expect_invalid_metadata(
    "{\"dependencies\":{\"test\":{\"url\":\"package\",\"sha512\":\"${_valid_hash}\",\"cacheDirectory\":\"valid\",\"archiveFile\":\"package.zip\",\"validationFile\":\"../outside\"}}}"
    archive
    "invalid archive metadata"
)
expect_invalid_metadata(
    "{\"dependencies\":{\"test\":{\"url\":\"package\",\"sha512\":\"bad\",\"cacheDirectory\":\"valid\",\"archiveFile\":\"package.zip\",\"validationFile\":\"native/header.h\"}}}"
    archive
    "invalid archive metadata"
)

# A directory at the validation-file path must not count as an extracted file.
file(MAKE_DIRECTORY "${_test_root}/payload/native" "${_test_root}/archive-cache/archives")
file(WRITE "${_test_root}/payload/native/header.h" "verified archive")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${_test_root}/archive-cache/archives/package.zip" --format=zip native
    WORKING_DIRECTORY "${_test_root}/payload"
    RESULT_VARIABLE _archive_result
    ERROR_VARIABLE _archive_error
)
if(NOT _archive_result EQUAL 0)
    message(FATAL_ERROR "Could not create dependency test archive: ${_archive_error}")
endif()
file(SHA512 "${_test_root}/archive-cache/archives/package.zip" _archive_hash)
file(
    WRITE "${_test_root}/archive-lock.json"
    "{\"dependencies\":{\"test\":{\"url\":\"unused\",\"sha512\":\"${_archive_hash}\",\"cacheDirectory\":\"valid\",\"archiveFile\":\"package.zip\",\"validationFile\":\"native/header.h\"}}}"
)
file(MAKE_DIRECTORY "${_test_root}/archive-cache/fetchcontent/valid-src/native/header.h")
set(GAMEWIP_DEPENDENCY_LOCK_FILE "${_test_root}/archive-lock.json")
set(GAMEWIP_DEPENDENCY_CACHE_DIR "${_test_root}/archive-cache")
set(GAMEWIP_DEPENDENCIES_OFFLINE ON)
gamewip_prepare_archive_dependency(test _archive_source)
file(READ "${_archive_source}/native/header.h" _archive_content)
if(NOT _archive_content STREQUAL "verified archive")
    message(FATAL_ERROR "Archive dependency did not replace the invalid cached validation path.")
endif()

file(REMOVE_RECURSE "${_test_root}")
message(STATUS "Dependency source publication and rollback passed.")
