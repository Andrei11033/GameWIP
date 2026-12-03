target_sources(
    Terminal
    PRIVATE line_input.cpp output_buffer.cpp scopes.cpp style.cpp terminal.cpp test_hooks.cpp
)

add_subdirectory(session)
