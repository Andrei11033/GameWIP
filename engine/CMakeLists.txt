# Action and WindowManager are retained, unbuilt reference sources. Desktop and
# Input remain independently consumable; the optional InputDesktop component
# links them when the selected platform has a window-input adapter.
# Test presets force Desktop hooks on so validation exercises deterministic
# failure paths in the same target configuration used by the test runners.
set(DESKTOP_ENABLE_TEST_HOOKS ${GAMEWIP_TESTS_REQUIRED} CACHE BOOL "Enable Desktop internal test hooks" FORCE)
add_subdirectory(desktop)
add_subdirectory(input)
