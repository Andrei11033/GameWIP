target_sources(
    Desktop
    PRIVATE
        message_dispatcher.cpp
        operations.cpp
)

if(DESKTOP_ENABLE_TEST_HOOKS)
    target_sources(Desktop PRIVATE test_hooks.cpp)
endif()

target_link_libraries(
    Desktop
    PRIVATE advapi32 comctl32 dwmapi dxgi dxguid gdi32 ole32 oleaut32 shell32 shcore user32 uuid uiautomationcore
)

if(MINGW)
    target_link_options(Desktop PRIVATE "-Wl,--exclude-all-symbols")
endif()

add_subdirectory(internal)
add_subdirectory(accessibility)
add_subdirectory(child_surface)
add_subdirectory(dialogs)
add_subdirectory(display)
add_subdirectory(shell)
add_subdirectory(transfer)
add_subdirectory(window)
