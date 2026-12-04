/// @file desktop_clipboard_header.cpp
/// @brief Standalone public-header compilation check for desktop/transfer/clipboard.h.

#include "desktop/transfer/clipboard.h"

static_assert(noexcept(GameWIP::Desktop::Clipboard::clear()));
static_assert(GameWIP::Desktop::Clipboard::kNoWait.count() == 0);
