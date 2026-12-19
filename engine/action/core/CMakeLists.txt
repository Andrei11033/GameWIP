add_subdirectory(processor)

target_sources(
    Action
    PRIVATE binding_capture.cpp binding_session.cpp control_format.cpp map.cpp profile.cpp
)
