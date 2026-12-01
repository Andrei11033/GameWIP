target_sources(
    FileSystem
    PRIVATE
        metadata.cpp
        mutations.cpp
        path.cpp
)

add_subdirectory(directory)
add_subdirectory(file)
