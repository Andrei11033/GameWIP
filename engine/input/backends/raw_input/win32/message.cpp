/// @file message.cpp
/// @brief Processes Win32 Raw Input packets and HID reports delivered through Raw Input.

#include "input/backends/raw_input/win32/internal/message.h"

#include "input/internal/results.h"
#include "input/platform/win32/internal/device_helpers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <span>

namespace GameWIP::Input::Platform::Win32
{
    GameWIP::Status::Types::Status handleRawInputMessage(
        SystemState &state,
        AttachmentState &attachment,
        std::uint32_t message,
        std::uint64_t wParam,
        std::int64_t lParam,
        bool &outHandled) noexcept
    {
        (void)wParam;
        (void)lParam;
        if(message != WM_INPUT || !attachment.rawInput.enabled || !attachment.rawInputPacketReady)
        {
            return {};
        }

        try
        {
            const std::size_t received = attachment.rawInputPacketSize;
            const std::span<const std::byte> rawBytes = std::span<const std::byte>{attachment.rawInputPacket}.first(received);
            const RAWINPUT &raw = attachment.rawInputData.front();

            // Process the keyboard report.
            if(raw.header.dwType == RIM_TYPEKEYBOARD && attachment.rawInput.enabled)
            {
                // Validate the packet size.
                if(received < offsetof(RAWINPUT, data.keyboard) + sizeof(RAWKEYBOARD))
                {
                    state.recordInvalidReport(
                        Code::InvalidData,
                        "The Raw Input keyboard packet is shorter than RAWKEYBOARD.",
                        Types::BackendKind::Win32RawInput);
                    return status(Code::NativeFailure);
                }

                // Resolve the keyboard device, including anonymous reports.
                DeviceBinding *keyboard = resolveRawDevice(state, attachment, Types::DeviceCategory::Keyboard, raw.header.hDevice);

                // Capture the raw report and decode the usage.
                if(keyboard != nullptr)
                {
                    appendRawReport(state, keyboard->id, Types::BackendKind::Win32RawInput, keyboard->sourcePersistentKey, rawBytes);
                }
                const std::uint32_t usage = rawKeyboardUsage(raw.data.keyboard);
                if(keyboard == nullptr)
                {
                    state.recordInvalidReport(
                        Code::NotFound,
                        "The Raw Input keyboard handle could not be registered.",
                        Types::BackendKind::Win32RawInput);
                    return status(Code::Success);
                }
                if(usage == 0)
                {
                    state.recordInvalidReport(
                        Code::Unsupported,
                        "The Raw Input keyboard packet has no recognized key usage.",
                        Types::BackendKind::Win32RawInput,
                        keyboard->id);
                    return status(Code::Success);
                }

                // Resolve standard and HID-only usages through one source-local lookup.
                ElementBinding *element = nullptr;
                const GameWIP::Status::Types::Status elementStatus = findOrAddKeyboardElement(state, *keyboard, usage, element);
                if(!elementStatus.ok())
                {
                    if(elementStatus.code() == Code::NotFound)
                    {
                        state.recordInvalidReport(
                            Code::NotFound,
                            "The Raw Input keyboard descriptor is no longer registered.",
                            Types::BackendKind::Win32RawInput,
                            keyboard->id);
                        return status(Code::Success);
                    }

                    return elementStatus;
                }

                if(element == nullptr)
                {
                    state.recordInvalidReport(
                        Code::NotFound,
                        "The Raw Input keyboard report has no matching element.",
                        Types::BackendKind::Win32RawInput,
                        keyboard->id);
                    return status(Code::Success);
                }

                // Publish the key state and keyboard fallback transition.
                const bool down = (raw.data.keyboard.Flags & RI_KEY_BREAK) == 0;
                publish(state, element->id, down, false);
                noteRawKeyboardTransition(
                    attachment,
                    usage,
                    (raw.data.keyboard.Flags & RI_KEY_E0) != 0,
                    down,
                    static_cast<std::uint32_t>(GetMessageTime()));
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }

            // Publish mouse movement, wheel, and button changes.
            if(raw.header.dwType == RIM_TYPEMOUSE && attachment.rawInput.enabled)
            {
                if(received < offsetof(RAWINPUT, data.mouse) + sizeof(RAWMOUSE))
                {
                    state.recordInvalidReport(
                        Code::InvalidData,
                        "The Raw Input mouse packet is shorter than RAWMOUSE.",
                        Types::BackendKind::Win32RawInput);
                    return status(Code::NativeFailure);
                }

                // Resolve the mouse device, including anonymous reports.
                DeviceBinding *mouse = resolveRawDevice(state, attachment, Types::DeviceCategory::Mouse, raw.header.hDevice);

                if(mouse == nullptr)
                {
                    return status(Code::Success);
                }
                const RAWMOUSE &data = raw.data.mouse;
                const bool relative = (data.usFlags & MOUSE_MOVE_ABSOLUTE) == 0;

                // Publish relative movement.
                if(relative && (data.lLastX != 0 || data.lLastY != 0))
                {
                    if(ElementBinding *movement = findRole(*mouse, ElementRole::MouseMovement); movement != nullptr)
                    {
                        publish(state, movement->id, Types::Vector2I64{data.lLastX, data.lLastY}, true);
                    }
                }

                // Publish wheel changes.
                if((data.usButtonFlags & RI_MOUSE_WHEEL) != 0 || (data.usButtonFlags & RI_MOUSE_HWHEEL) != 0)
                {
                    if(ElementBinding *wheel = findRole(*mouse, ElementRole::MouseWheel); wheel != nullptr)
                    {
                        publish(
                            state,
                            wheel->id,
                            Types::Vector2F32{
                                (data.usButtonFlags & RI_MOUSE_WHEEL) != 0 ? static_cast<float>(static_cast<SHORT>(data.usButtonData)) / WHEEL_DELTA
                                                                           : 0.0F,
                                (data.usButtonFlags & RI_MOUSE_HWHEEL) != 0 ? static_cast<float>(static_cast<SHORT>(data.usButtonData)) / WHEEL_DELTA
                                                                            : 0.0F},
                            true);
                    }
                }

                // Map button flags to standard controls.
                const std::array<Types::StandardId, 5> buttons{
                    {Standard::Mouse::Left, Standard::Mouse::Right, Standard::Mouse::Middle, Standard::Mouse::X1, Standard::Mouse::X2}};
                const std::array<std::pair<USHORT, USHORT>, 5> transitions{
                    {{RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP},
                     {RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP},
                     {RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP},
                     {RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP},
                     {RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP}}};

                for(std::size_t index = 0; index < buttons.size(); ++index)
                {
                    if((data.usButtonFlags & transitions[index].first) != 0 || (data.usButtonFlags & transitions[index].second) != 0)
                    {
                        if(ElementBinding *button = standardElement(*mouse, buttons[index]); button != nullptr)
                        {
                            publish(state, button->id, (data.usButtonFlags & transitions[index].first) != 0, false);
                        }
                    }
                }

                // Preserve the native report.
                appendRawReport(state, mouse->id, Types::BackendKind::Win32RawInput, mouse->sourcePersistentKey, rawBytes);
                outHandled = true;
                return GameWIP::Status::Types::Status{};
            }
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            return status(Code::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Platform::Win32
