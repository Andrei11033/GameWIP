# Select only implemented HID transport backends.
if(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    add_subdirectory(win32)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(linux)
else()
    message(FATAL_ERROR "HIDDevice has no transport implementation for ${CMAKE_SYSTEM_NAME}.")
endif()
