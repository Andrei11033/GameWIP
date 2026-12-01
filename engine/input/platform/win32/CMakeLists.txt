target_sources(
    Input
    PRIVATE
        attachment.cpp
        devices.cpp
        directinput.cpp
        directinput_poll.cpp
        events.cpp
        gameinput.cpp
        hid.cpp
        hid_reports.cpp
        messages.cpp
        text.cpp
)

add_subdirectory(internal)

if(NOT COMMAND gamewip_prepare_archive_dependency)
    include("${PROJECT_SOURCE_DIR}/cmake/GameWIPDependencies.cmake")
endif()

gamewip_prepare_archive_dependency(gameinput GAMEWIP_GAMEINPUT_PACKAGE_DIR)
target_include_directories(Input SYSTEM PRIVATE "${GAMEWIP_GAMEINPUT_PACKAGE_DIR}/native/include/v1")
target_link_libraries(
    Input
    PRIVATE kernel32 user32 hid imm32 setupapi ole32 dxguid
)
