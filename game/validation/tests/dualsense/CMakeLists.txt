if(NOT GAMEWIP_BUILD_INPUT_EXTENSIONS)
    return()
endif()

gamewip_add_test_module(
    NAME dualsense
    SOURCES
        # Module entry points
        module.cpp
        dualsense_test.cpp
        dualsense_test.h
    LINK_LIBRARIES InputDualSense TestSupport
)
