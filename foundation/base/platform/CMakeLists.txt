if(NOT COMMAND gamewip_add_platform_backend)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
endif()

gamewip_resolve_platform_id(gamewip_base_platform_id)

set(gamewip_base_platforms win32 linux macos)
if(NOT gamewip_base_platform_id IN_LIST gamewip_base_platforms)
    message(FATAL_ERROR "GameWIP::Base has no thread-name implementation for platform '${gamewip_base_platform_id}'.")
endif()

gamewip_add_platform_backend(TARGET GameWIPBase ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
