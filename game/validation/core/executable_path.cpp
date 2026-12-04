/// @file executable_path.cpp
/// @brief Exposes platform executable discovery to validation tools.

#include "validation/executable_path.h"

#include "validation/platform/backend.h"

namespace GameWIP::Validation
{
    std::filesystem::path currentExecutablePath()
    {
        return Platform::currentExecutablePath();
    }
} // namespace GameWIP::Validation
