target_sources(FileSystem PRIVATE backend.h)

gamewip_add_platform_backend(TARGET FileSystem ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
