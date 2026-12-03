target_sources(HIDDevice PRIVATE device_win32.cpp)
target_link_libraries(HIDDevice PRIVATE hid setupapi GameWIP::Unicode)
