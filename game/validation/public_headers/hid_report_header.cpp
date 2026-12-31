/// @file hid_report_header.cpp
/// @brief Verifies that the HID report header is self-contained.

#include "hid/report.h"

#include <type_traits>
#include <utility>

static_assert(std::is_same_v<decltype(std::declval<GameWIP::HID::ReportWriter &>().clear()), GameWIP::Status::Types::Result<void>>);
