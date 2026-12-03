target_sources(
    Input
    PRIVATE frame.cpp health.cpp synthetic.cpp system.cpp value.cpp visibility.cpp
)

add_subdirectory(backend_writer)
add_subdirectory(decoder)
