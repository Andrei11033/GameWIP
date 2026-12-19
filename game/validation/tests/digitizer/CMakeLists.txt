if(NOT TARGET InputDigitizer)
    return()
endif()

gamewip_add_test_module(
    NAME digitizer
    SOURCES
        # Module entry points
        module.cpp
        digitizer_test.cpp
        digitizer_test.h
    LINK_LIBRARIES InputDigitizer TestSupport
)
