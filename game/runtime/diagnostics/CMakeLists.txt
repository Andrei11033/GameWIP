target_sources(
    GameWIP
    PRIVATE action_bindings.cpp action_bindings.h display_report.cpp display_report.h runtime_diagnostics.h runtime_status.cpp window_reports.cpp
)

add_subdirectory(internal)
add_subdirectory(input)
