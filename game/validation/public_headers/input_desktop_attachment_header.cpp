/// @file input_desktop_attachment_header.cpp
/// @brief Input Desktop attachment public-header self-containment compile check.

#include "input/desktop/attachment.h"

#include <type_traits>

static_assert(std::is_default_constructible_v<GameWIP::Input::Attachment>);
