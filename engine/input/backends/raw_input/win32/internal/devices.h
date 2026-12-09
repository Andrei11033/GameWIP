/// @file devices.h
/// @brief Private Raw Input registration operations.
#pragma once

#include "input/platform/win32/internal/attachment_state.h"

namespace GameWIP::Input::Platform::Win32
{
    [[nodiscard]] GameWIP::Status::Types::Status registerRawInputCollection(AttachmentState &attachment, USHORT usagePage, USHORT usage, DWORD flags);
    [[nodiscard]] GameWIP::Status::Types::Status unregisterRawInput(AttachmentState &attachment) noexcept;
} // namespace GameWIP::Input::Platform::Win32
