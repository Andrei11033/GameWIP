target_sources(
    Input
    PRIVATE events.cpp frame.cpp health.cpp standard.cpp synthetic.cpp value.cpp visibility.cpp
)

add_subdirectory(backend_writer)
add_subdirectory(decoder)
add_subdirectory(system)
