add_subdirectory(internal)

target_sources(
    Input
    PRIVATE backend_policy.h attachment.cpp module.cpp provider.cpp
)
