/// @file raw_input_packet.h
/// @brief Shared Win32 WM_INPUT packet capture for independent backend modules.
#pragma once

#include "input/platform/win32/internal/attachment_state.h"

#include <cstdint>

namespace GameWIP::Input::Platform::Win32
{
    void prepareRawInputPacket(SystemState &state, AttachmentState &attachment, std::int64_t lParam) noexcept;
}
