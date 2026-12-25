# Desktop, Input, Action, and WindowManager are independently consumable. The
# optional InputDesktop component links Desktop and Input when the selected
# platform has a window-input adapter.
# Test presets force Desktop hooks on so validation exercises deterministic
# failure paths in the same target configuration used by the test runners.
set(DESKTOP_ENABLE_TEST_HOOKS ${GAMEWIP_TESTS_REQUIRED} CACHE BOOL "Enable Desktop internal test hooks" FORCE)
add_subdirectory(desktop)
add_subdirectory(input)
add_subdirectory(action)
add_subdirectory(window_manager)
