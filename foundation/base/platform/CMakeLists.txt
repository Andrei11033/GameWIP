if(NOT COMMAND gamewip_add_platform_backend)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
endif()

gamewip_resolve_platform_id(gamewip_base_platform_id)

if(gamewip_base_platform_id STREQUAL "win32")
    gamewip_add_platform_backend(TARGET GameWIPBase ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
elseif(gamewip_base_platform_id STREQUAL "linux")
    gamewip_add_platform_backend(TARGET GameWIPBase ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
elseif(gamewip_base_platform_id STREQUAL "macos")
    gamewip_add_platform_backend(TARGET GameWIPBase ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
