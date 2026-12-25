/// @file attachment_state.h
/// @brief Private Win32 attachment state and cross-translation-unit helpers.
#pragma once

#include "input/internal/system_state.h"
#include "input/internal/value.h"
#include "input/internal/provider_registry.h"
#include "input/platform/win32/internal/device_registry.h"
#include "input/platform/win32/internal/keyboard_transition.h"
#include "input/backends/direct_input/win32/internal/state.h"
#include "input/backends/hid/win32/internal/state.h"
#include "input/backends/precision_touchpad/win32/internal/precision_touchpad.h"
#include "input/backends/raw_input/win32/internal/state.h"
#include "input/backends/window_message/win32/internal/state.h"
#include "input/standard.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "base/platform/win32/dynamic_library.h"

#include <windows.h>

namespace GameWIP::Input::Internal::Win32
{
    struct AttachmentState : DeviceRegistry
    {
        using DeviceRegistry::DeviceBinding;
        using DeviceRegistry::ElementBinding;
        using DeviceRegistry::ElementRole;

        // Attached System and window
        System *system = nullptr;
        SystemState *state = nullptr;
        void *windowHandle = nullptr;
        bool attached = false;
        std::uint64_t providerToken = 0;

        // Backend modules attached to the caller-owned window.
        std::vector<Types::BackendInfo> backendStatuses{};
        Backends::RawInput::Win32::State rawInput{};
        Backends::Hid::Win32::HidAttachmentState hid{};
        Backends::DirectInput::Win32::State directInput{};
        Backends::WindowMessage::Win32::State windowMessages{};
        Backends::PrecisionTouchpad::Win32::State precisionTouchpad{};

        // One parsed WM_INPUT packet is shared by the Raw Input and HID modules.
        std::vector<std::byte> rawInputPacket{};
        std::array<RAWINPUT, 1> rawInputData{};
        std::size_t rawInputPacketSize = 0;
        bool rawInputPacketReady = false;

        // Correlation state is shared because Raw Input and window messages may observe the same key transition.
        KeyboardTransitionCoordinator keyboardTransitions{};

        AttachmentState()
        {
            backendStatuses.reserve(Backends::modules().size());
        }
    };

} // namespace GameWIP::Input::Internal::Win32

namespace GameWIP::Input::Platform::Win32
{
    using ::GameWIP::Input::Internal::SystemState;
    using ::GameWIP::Input::Internal::Win32::AttachmentState;
    using GameWIP::Status::Types::Code;
    using DeviceBinding = DeviceRegistry::DeviceBinding;
    using ElementBinding = DeviceRegistry::ElementBinding;
    using ElementRole = DeviceRegistry::ElementRole;
    using RawInputState = ::GameWIP::Input::Internal::Backends::RawInput::Win32::State;
    using DirectInputState = ::GameWIP::Input::Internal::Backends::DirectInput::Win32::State;
    using WindowMessageState = ::GameWIP::Input::Internal::Backends::WindowMessage::Win32::State;
    using PrecisionTouchpadState = ::GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32::State;
    using ::GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32::PrecisionTouchpadApi;
    using PrecisionTouchpadDevice = ::GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32::Device;
    using PrecisionTouchpadContact = ::GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32::Contact;
    using PrecisionTouchpadDiscoveredDevice = ::GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32::DiscoveredDevice;
    using ::GameWIP::Input::Internal::Win32::KeyboardTransition;

    /// ------------------------------------------------------------
    /// Published values and raw reports
    /// ------------------------------------------------------------

    void publish(
        SystemState &state,
        Types::ElementId id,
        const Types::Value &value,
        bool relative,
        Types::Timestamp timestamp = {},
        Types::EventCause cause = Types::EventCause::Reported) noexcept;
    void appendRawReport(
        SystemState &state,
        Types::DeviceId device,
        Types::BackendKind backend,
        std::string_view sourcePersistentKey,
        std::span<const std::byte> bytes,
        std::span<const Types::HidFieldValue> fields = {}) noexcept;

    /// ------------------------------------------------------------
    /// Text input
    /// ------------------------------------------------------------

    void invalidateFocus(SystemState &state, AttachmentState &attachment, Types::SurfaceId surface) noexcept;

    /// ------------------------------------------------------------
    /// Backend selection and status
    /// ------------------------------------------------------------

    void setBackendStatus(AttachmentState &attachment, Types::BackendKind backend, Types::BackendStatus status, std::string_view detail = {});

    /// ------------------------------------------------------------
    /// DirectInput provider
    /// ------------------------------------------------------------

    [[nodiscard]] GameWIP::Status::Types::Status initializeDirectInput(AttachmentState &attachment) noexcept;
    void shutdownDirectInput(AttachmentState &attachment) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status enumerateDirectInputDevices(AttachmentState &attachment, SystemState &state) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status pollDirectInput(AttachmentState &attachment, SystemState &state) noexcept;

    /// ------------------------------------------------------------
    /// Keyboard mapping and Window-message fallback
    /// ------------------------------------------------------------

    [[nodiscard]] std::uint32_t rawKeyboardUsage(const RAWKEYBOARD &keyboard) noexcept;
    void noteRawKeyboardTransition(
        AttachmentState &attachment,
        std::uint32_t usage,
        bool extended,
        bool pressed,
        std::uint32_t messageTime,
        Types::SurfaceId surface) noexcept;
    void queueWindowKeyboardTransition(
        SystemState &state,
        AttachmentState &attachment,
        std::uint32_t usage,
        bool extended,
        bool pressed,
        std::uint32_t messageTime) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status processWindowKeyboardTransitions(SystemState &state, AttachmentState &attachment);

    /// ------------------------------------------------------------
    /// Raw Input device discovery
    /// ------------------------------------------------------------

    [[nodiscard]] GameWIP::Status::Types::Status startPrecisionTouchpadDiscovery(AttachmentState &attachment) noexcept;
    void requestPrecisionTouchpadRefresh(AttachmentState &attachment) noexcept;
    void capturePrecisionTouchpadDiscovery(SystemState &state, AttachmentState &attachment) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status initializePrecisionTouchpad(AttachmentState &attachment) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status shutdownPrecisionTouchpad(AttachmentState &attachment) noexcept;
    void processPrecisionTouchpadMessage(SystemState &state, AttachmentState &attachment, std::uint32_t message, std::uint64_t wParam) noexcept;
    [[nodiscard]] bool enumerateNativeDevices(SystemState &state, AttachmentState &attachment);
    [[nodiscard]] bool addRawDevice(SystemState &state, AttachmentState &attachment, Types::DeviceCategory category, HANDLE nativeDevice);
    [[nodiscard]] DeviceBinding *resolveRawDevice(
        SystemState &state,
        AttachmentState &attachment,
        Types::DeviceCategory category,
        HANDLE nativeDevice);
} // namespace GameWIP::Input::Platform::Win32
