target_sources(
    Input
    PRIVATE
        frame.cpp
        synthetic.cpp
        system.cpp
        value.cpp
)

add_subdirectory(backend_writer)
add_subdirectory(decoder)
