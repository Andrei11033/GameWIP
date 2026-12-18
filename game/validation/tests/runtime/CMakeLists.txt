gamewip_add_test_module(
    NAME runtime
    SOURCES runtime_actions_test.cpp "${PROJECT_SOURCE_DIR}/game/runtime/actions/runtime_actions.cpp"
    LINK_LIBRARIES Action Input Logger TestSupport
)
