/// @file desktop_shell_registration_header.cpp
/// @brief Verifies desktop/shell/registration.h in isolation.

#include "desktop/shell/registration.h"

static_assert(noexcept(GameWIP::Desktop::Registration::registerFileExtension({})));
