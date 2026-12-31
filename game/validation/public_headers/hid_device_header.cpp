/// @file hid_device_header.cpp
/// @brief Verifies that the HID device header is self-contained.

#include "hid/device.h"

#include <type_traits>
#include <utility>

static_assert(std::is_same_v<decltype(std::declval<GameWIP::HID::DeviceConnection &>().writeOutput({})), GameWIP::Status::Types::Result<void>>);
