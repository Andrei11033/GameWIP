target_sources(HIDDevice PRIVATE transport.cpp)
target_link_libraries(HIDDevice PRIVATE hid setupapi GameWIP::Unicode)
