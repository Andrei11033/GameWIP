set(backend_kind Win32PrecisionTouchpad)
set(backend_entry_point gamewip_input_backend_precision_touchpad)
set(backend_unavailable_detail "No Precision Touchpad implementation for ${GAMEWIP_PLATFORM_ID}")
set(backend_available_option "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${GAMEWIP_PLATFORM_ID}/CMakeLists.txt")
    add_subdirectory("${GAMEWIP_PLATFORM_ID}")
    set(backend_available_option AVAILABLE)
endif()
gamewip_register_input_backend(
    NAME precision_touchpad
    KIND ${backend_kind}
    ENTRY_POINT ${backend_entry_point}
    UNAVAILABLE_DETAIL "${backend_unavailable_detail}"
    ${backend_available_option}
    REQUIRES_ATTACHMENT
)
