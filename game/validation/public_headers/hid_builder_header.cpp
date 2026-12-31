/// @file hid_builder_header.cpp
/// @brief Verifies that the HID builder header is self-contained.

#include "hid/builder.h"

#include <type_traits>
#include <utility>

static_assert(std::is_same_v<decltype(std::declval<GameWIP::HID::DescriptorBuilder &>().endCollection()), GameWIP::Status::Types::Result<void>>);
