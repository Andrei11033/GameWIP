add_subdirectory(internal)

target_sources(Input PRIVATE backend_policy.h module.cpp poll.cpp provider.cpp)
