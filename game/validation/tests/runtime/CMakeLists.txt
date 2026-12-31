gamewip_add_test_module(
    NAME runtime
    SOURCES
        runtime_actions_test.cpp
        "${PROJECT_SOURCE_DIR}/game/runtime/diagnostics/input/control_names.cpp"
        "${PROJECT_SOURCE_DIR}/game/runtime/options/runtime_options.cpp"
        "${PROJECT_SOURCE_DIR}/game/runtime/actions/runtime_actions.cpp"
        "${PROJECT_SOURCE_DIR}/game/runtime/actions/settings/action_map.cpp"
    LINK_LIBRARIES Action Input Logger TestSupport
)
