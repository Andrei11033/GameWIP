/// @file text.h
/// @brief Private UTF-16 and IME text helpers for the Window Message backend.
#pragma once

#include "input/platform/win32/internal/attachment_state.h"

#include <imm.h>

namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
{
    namespace Types = ::GameWIP::Input::Types;
    using ::GameWIP::Input::Internal::SystemState;
    using ::GameWIP::Input::Internal::Win32::AttachmentState;

    void appendTextUtf8(
        SystemState &state,
        AttachmentState &attachment,
        std::string_view utf8,
        Types::EventKind kind,
        std::size_t selectionStartBytes = 0,
        std::size_t selectionLengthBytes = 0,
        bool canceled = false) noexcept;
    void appendText(SystemState &state, AttachmentState &attachment, char32_t scalar) noexcept;
    void appendImeText(
        SystemState &state,
        AttachmentState &attachment,
        HIMC context,
        DWORD compositionFlag,
        Types::EventKind kind,
        LONG cursorPosition = 0) noexcept;
    void handleUtf16(SystemState &state, AttachmentState &attachment, char16_t codeUnit) noexcept;
} // namespace GameWIP::Input::Internal::Backends::WindowMessage::Win32
