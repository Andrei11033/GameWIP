set(INPUT_TEST_LINK_LIBRARIES Input Desktop TestSupport)
if(TARGET GameWIP::InputDesktop)
    list(APPEND INPUT_TEST_LINK_LIBRARIES GameWIP::InputDesktop)
endif()

gamewip_add_test_module(
    NAME input
    SOURCES
        # Module entry points
        module.cpp
        input_test.cpp
        input_test.h
        input_configuration.h
        decoder_group_test.cpp
        decoder_group_test.h
        decoder_feature_test.cpp
        decoder_feature_test.h
        decoder_metadata_test.cpp
        decoder_metadata_test.h
        decoder_visibility_test.cpp
        decoder_visibility_test.h
        decoder_failure_test.cpp
        decoder_failure_test.h
    LINK_LIBRARIES ${INPUT_TEST_LINK_LIBRARIES}
)

add_subdirectory(platform)
