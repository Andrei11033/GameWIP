/// @file provider.h
/// @brief Private Win32 Window Message backend operations.
#pragma once

#include "input/platform/win32/internal/attachment_state.h"

#include <cstdint>

namespace GameWIP::Input::Platform::Win32
{
    [[nodiscard]] GameWIP::Status::Types::Status handleWindowMessage(
        SystemState &state,
        AttachmentState &attachment,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept;
}
