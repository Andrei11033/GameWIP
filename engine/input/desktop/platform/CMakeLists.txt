if(NOT COMMAND gamewip_add_platform_backend)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
endif()

target_sources(InputDesktop PRIVATE backend.h)

gamewip_add_platform_backend(TARGET InputDesktop ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
