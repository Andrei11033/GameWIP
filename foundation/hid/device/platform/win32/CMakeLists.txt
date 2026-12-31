add_subdirectory(internal)

target_sources(HIDDevice PRIVATE monitor.cpp transport.cpp)
target_link_libraries(HIDDevice PRIVATE cfgmgr32 hid setupapi GameWIP::Win32Support)
