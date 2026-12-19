target_sources(HIDDevice PRIVATE backend.h)

gamewip_add_platform_backend(TARGET HIDDevice ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
