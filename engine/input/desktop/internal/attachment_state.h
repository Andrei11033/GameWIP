/// @file attachment_state.h
/// @brief Portable owner state for one Input Desktop attachment.

#pragma once

#include "input/desktop/platform/backend.h"

namespace GameWIP::Input::Desktop::Internal
{
    /// @brief Owns the selected platform's state for one attachment.
    struct AttachmentState
    {
        Platform::AttachmentDataOwner platform{};
    };
} // namespace GameWIP::Input::Desktop::Internal
