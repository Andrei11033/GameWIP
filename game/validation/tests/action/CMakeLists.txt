gamewip_add_test_module(
    NAME action
    SOURCES
        # Module entry points
        module.cpp
        action_test.cpp
        action_test.h
        # Focused behavior suites
        action_selectors_test.inl
        action_profile_test.inl
        action_gesture_test.inl
        action_chord_test.inl
        action_value_test.inl
        action_capture_test.inl
        action_scope_test.inl
    LINK_LIBRARIES Action Input TestSupport
)
