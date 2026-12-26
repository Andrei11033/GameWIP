gamewip_add_test_module(
    NAME window_manager
    SOURCES module.cpp window_manager_test.cpp window_manager_test.h
    LINK_LIBRARIES WindowManager Desktop Input Action TestSupport
)

if(TARGET GameWIP::InputDesktop)
    target_link_libraries(GameWIPTestModule_window_manager PRIVATE GameWIP::InputDesktop)
    target_compile_definitions(GameWIPTestModule_window_manager PRIVATE WINDOW_MANAGER_TEST_HAS_INPUT_DESKTOP=1)
else()
    target_compile_definitions(GameWIPTestModule_window_manager PRIVATE WINDOW_MANAGER_TEST_HAS_INPUT_DESKTOP=0)
endif()

if(GAMEWIP_TESTS_REQUIRED)
    target_compile_definitions(GameWIPTestModule_window_manager PRIVATE WINDOW_MANAGER_INTERNAL_TEST_HOOKS=1)
endif()
