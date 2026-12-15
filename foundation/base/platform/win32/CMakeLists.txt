target_sources(
    GameWIPBase
    INTERFACE
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dynamic_library.h>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/thread_name.h>"
)
