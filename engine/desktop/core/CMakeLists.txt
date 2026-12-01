target_sources(
    Desktop
    PRIVATE
        cursor.cpp
        events.cpp
        renderer_bridge.cpp
)

add_subdirectory(accessibility)
add_subdirectory(child_surface)
add_subdirectory(dialogs)
add_subdirectory(display)
add_subdirectory(shell)
add_subdirectory(transfer)
add_subdirectory(window)

if(DESKTOP_ENABLE_TEST_HOOKS)
    target_sources(Desktop PRIVATE test_hooks.cpp)
endif()
