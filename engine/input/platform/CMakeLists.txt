gamewip_resolve_platform_id(INPUT_PLATFORM_ID)
set(INPUT_PLATFORM_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/${INPUT_PLATFORM_ID}")

if(EXISTS "${INPUT_PLATFORM_DIRECTORY}/CMakeLists.txt")
    add_subdirectory("${INPUT_PLATFORM_ID}")
else()
    message(STATUS "Input shared platform attachment is unavailable for '${INPUT_PLATFORM_ID}'.")
endif()
