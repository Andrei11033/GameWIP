target_sources(GameWIPValidationProcess PRIVATE backend.h)

gamewip_add_platform_backend(TARGET GameWIPValidationProcess ROOT "${CMAKE_CURRENT_SOURCE_DIR}")

# Native runtime probes require binaries that this host can execute.
if(NOT CMAKE_CROSSCOMPILING OR GAMEWIP_TARGET_NATIVE_ARCHITECTURE)
    set(GAMEWIP_VALIDATION_RUN_RUNTIME_PROBE ON PARENT_SCOPE)
endif()
