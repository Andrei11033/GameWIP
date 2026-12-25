if(NOT COMMAND gamewip_add_platform_backend)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPPlatform.cmake")
endif()

gamewip_add_platform_backend(TARGET WindowManager ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
