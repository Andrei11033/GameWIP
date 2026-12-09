target_sources(
    Input
    PRIVATE backend_writer.h control_identity.h decoder_state.h profiling.h provider_registry.cpp provider_registry.h results.h system_state.h value.h
)

add_subdirectory(helpers)
