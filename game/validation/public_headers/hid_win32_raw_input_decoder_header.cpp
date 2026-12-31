/// @file hid_win32_raw_input_decoder_header.cpp
/// @brief Verifies that the Win32 HID Raw Input decoder header is self-contained.

#include "hid/win32/raw_input_decoder.h"

#include <type_traits>

static_assert(!std::is_copy_constructible_v<GameWIP::HID::Win32::RawInputDecoder>);
