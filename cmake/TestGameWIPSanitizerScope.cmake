# Check that sanitizer options do not reach targets created before project instrumentation.
if(
    NOT DEFINED PROJECT_SOURCE_DIR OR NOT DEFINED WORK_DIR OR NOT DEFINED GENERATOR OR NOT DEFINED CXX_COMPILER
    OR NOT DEFINED GAMEWIP_CMAKE_MINIMUM_VERSION
)
    message(FATAL_ERROR "Sanitizer scope validation requires source, work directory, generator, compiler, and minimum CMake version.")
endif()

file(MAKE_DIRECTORY "${WORK_DIR}/source/external")
file(WRITE "${WORK_DIR}/source/external/CMakeLists.txt" "add_library(third_party STATIC external.cpp)\n")
file(WRITE "${WORK_DIR}/source/external/external.cpp" "int external() { return 1; }\n")
file(WRITE "${WORK_DIR}/source/first.cpp" "int first() { return 2; }\n")
file(WRITE "${WORK_DIR}/source/main.cpp" "int first(); int external(); int main() { return first() + external() == 3 ? 0 : 1; }\n")
file(WRITE "${WORK_DIR}/source/CMakeLists.txt" [=[
cmake_minimum_required(VERSION "${GAMEWIP_CMAKE_MINIMUM_VERSION}")
project(SanitizerScope LANGUAGES CXX)
include("${MODULE_PATH}")
add_subdirectory(external)
gamewip_enable_sanitizers()
add_library(first_party STATIC first.cpp)
add_executable(probe main.cpp)
target_link_libraries(probe PRIVATE first_party third_party)

get_target_property(external_compile third_party COMPILE_OPTIONS)
get_target_property(external_link third_party LINK_OPTIONS)
get_target_property(first_compile first_party COMPILE_OPTIONS)
get_target_property(probe_link probe LINK_OPTIONS)
foreach(sanitizer IN ITEMS address undefined)
    if(GAMEWIP_ENABLE_ADDRESS_SANITIZER AND sanitizer STREQUAL "address" OR
       GAMEWIP_ENABLE_UNDEFINED_BEHAVIOR_SANITIZER AND sanitizer STREQUAL "undefined")
        if(external_compile MATCHES "-fsanitize=${sanitizer}" OR external_link MATCHES "-fsanitize=${sanitizer}")
            message(FATAL_ERROR "Third-party target received ${sanitizer} instrumentation.")
        endif()
        if(NOT first_compile MATCHES "-fsanitize=${sanitizer}" OR NOT probe_link MATCHES "-fsanitize=${sanitizer}")
            message(FATAL_ERROR "First-party target is missing ${sanitizer} instrumentation.")
        endif()
    endif()
endforeach()
]=])

set(configure
    "${CMAKE_COMMAND}" -S "${WORK_DIR}/source" -B "${WORK_DIR}/build" -G "${GENERATOR}"
    "-DCMAKE_CXX_COMPILER=${CXX_COMPILER}"
    "-DCMAKE_CXX_FLAGS=${CXX_FLAGS}"
    "-DMODULE_PATH=${PROJECT_SOURCE_DIR}/cmake/GameWIPSanitizers.cmake"
    "-DGAMEWIP_CMAKE_MINIMUM_VERSION=${GAMEWIP_CMAKE_MINIMUM_VERSION}"
    "-DGAMEWIP_ENABLE_ADDRESS_SANITIZER=${TEST_ADDRESS}"
    "-DGAMEWIP_ENABLE_UNDEFINED_BEHAVIOR_SANITIZER=${TEST_UNDEFINED}"
)
if(MAKE_PROGRAM)
    list(APPEND configure "-DCMAKE_MAKE_PROGRAM=${MAKE_PROGRAM}")
endif()
if(NOT VERIFY_BUILD)
    list(APPEND configure "-DGAMEWIP_ADDRESS_SANITIZER_AVAILABLE=TRUE" "-DGAMEWIP_UNDEFINED_BEHAVIOR_SANITIZER_AVAILABLE=TRUE")
endif()
execute_process(COMMAND ${configure} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Sanitizer scope configuration failed.\n${output}\n${error}")
endif()

if(VERIFY_BUILD)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${WORK_DIR}/build" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Sanitizer scope build failed.\n${output}\n${error}")
    endif()
endif()

message(STATUS "First-party sanitizer compile and link scope is valid.")
