set(backend_kind GameInput)
set(backend_entry_point gamewip_input_backend_game_input)
set(backend_unavailable_detail "No GameInput implementation for ${GAMEWIP_PLATFORM_ID}")
set(backend_available_option "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${GAMEWIP_PLATFORM_ID}/CMakeLists.txt")
    add_subdirectory("${GAMEWIP_PLATFORM_ID}")
    set(backend_available_option AVAILABLE)
endif()
gamewip_register_input_backend(
    NAME game_input
    KIND ${backend_kind}
    ENTRY_POINT ${backend_entry_point}
    UNAVAILABLE_DETAIL "${backend_unavailable_detail}"
    ${backend_available_option}
)
