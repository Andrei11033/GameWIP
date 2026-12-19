/// @file raw_input_packet.cpp
/// @brief Captures each Win32 WM_INPUT packet once for all selected backends.
#include "input/platform/win32/internal/helpers/raw_input_packet.h"

#include "input/internal/provider_registry.h"

#include <algorithm>
#include <cstddef>
#include <span>

namespace GameWIP::Input::Platform::Win32
{
    namespace
    {
        using GameWIP::Status::Types::Code;

        constexpr std::size_t kMaximumRawInputPacketBytes = std::size_t{8} * 1024U * 1024U;

        [[nodiscard]] Types::BackendKind failureBackend(const SystemState &state) noexcept
        {
            if(Internal::backendSelected(state.configuration, Types::BackendKind::Win32RawInput))
            {
                return Types::BackendKind::Win32RawInput;
            }
            return Types::BackendKind::Win32Hid;
        }
    } // namespace

    void prepareRawInputPacket(SystemState &state, AttachmentState &attachment, std::int64_t lParam) noexcept
    {
        attachment.rawInputPacketReady = false;
        attachment.rawInputPacketSize = 0;

        const bool rawInputSelected = Internal::backendSelected(state.configuration, Types::BackendKind::Win32RawInput);
        const bool hidSelected = Internal::backendSelected(state.configuration, Types::BackendKind::Win32Hid);
        if(!rawInputSelected && !hidSelected)
        {
            return;
        }

        const Types::BackendKind backend = failureBackend(state);
        const HRAWINPUT rawHandle = reinterpret_cast<HRAWINPUT>(static_cast<std::uintptr_t>(lParam));
        UINT byteCount = 0;
        if(GetRawInputData(rawHandle, RID_INPUT, nullptr, &byteCount, sizeof(RAWINPUTHEADER)) != 0 || byteCount == 0)
        {
            state.recordInvalidReport(Code::NativeFailure, "GetRawInputData could not determine the packet size.", backend);
            return;
        }
        if(byteCount > kMaximumRawInputPacketBytes)
        {
            state.recordInvalidReport(Code::SizeLimitExceeded, "The Raw Input packet exceeds the 8 MiB packet limit.", backend);
            return;
        }

        try
        {
            attachment.rawInputPacket.resize(byteCount);
        }
        catch(...)
        {
            state.recordInvalidReport(Code::OutOfMemory, "The Raw Input packet buffer could not be allocated.", backend);
            return;
        }

        UINT received = byteCount;
        if(GetRawInputData(rawHandle, RID_INPUT, attachment.rawInputPacket.data(), &received, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1))
        {
            const DWORD nativeCode = GetLastError();
            state.recordInvalidReport(
                Code::NativeFailure,
                "GetRawInputData could not read the packet.",
                backend,
                std::nullopt,
                GameWIP::Status::Types::NativeCode{
                    .domain = GameWIP::Status::Types::NativeCodeDomain::Win32Error,
                    .value = static_cast<std::int64_t>(nativeCode),
                });
            return;
        }
        if(received < sizeof(RAWINPUTHEADER) || received > byteCount)
        {
            state.recordInvalidReport(Code::InvalidData, "GetRawInputData returned an inconsistent packet size.", backend);
            return;
        }

        attachment.rawInputPacketSize = received;
        const std::span<const std::byte> packet = std::span{attachment.rawInputPacket}.first(received);
        std::span<std::byte> rawInputStorage = std::as_writable_bytes(std::span{attachment.rawInputData});
        const std::size_t copiedBytes = std::min(packet.size(), rawInputStorage.size());
        std::ranges::copy(packet.first(copiedBytes), rawInputStorage.begin());
        attachment.rawInputPacketReady = true;
    }
} // namespace GameWIP::Input::Platform::Win32
