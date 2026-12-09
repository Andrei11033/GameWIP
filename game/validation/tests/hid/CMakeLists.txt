gamewip_add_test_module(
    NAME hid
    SOURCES
        # Module entry points
        module.cpp
        hid_test.cpp
        hid_test.h
    LINK_LIBRARIES HID HIDDevice TestSupport
)
