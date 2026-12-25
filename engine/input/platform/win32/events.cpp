/// @file events.cpp
/// @brief Win32 value publication and keyboard transition handling.

#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/platform/win32/internal/keyboard_mapping.h"
#include "input/internal/backend_writer.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>

namespace GameWIP::Input::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Focus and value publication
    /// ------------------------------------------------------------

    void invalidateFocus(SystemState &state, AttachmentState &attachment, Types::SurfaceId surface) noexcept
    {
        for(std::size_t bindingIndex = 0; bindingIndex < attachment.devices.size(); ++bindingIndex)
        {
            DeviceBinding &device = attachment.devices[bindingIndex];
            if(!device.connected)
            {
                continue;
            }

            const bool alreadyProcessed = std::any_of(
                attachment.devices.begin(),
                attachment.devices.begin() + static_cast<std::ptrdiff_t>(bindingIndex),
                [&device](const DeviceBinding &candidate)
                {
                    return candidate.connected && candidate.id == device.id;
                });
            if(alreadyProcessed)
            {
                continue;
            }

            const std::size_t deviceIndex = state.findDeviceIndex(device.id);
            if(deviceIndex == state.devices.size())
            {
                continue;
            }

            for(const Types::ElementInfo &element : state.devices[deviceIndex].elements)
            {
                if(Types::ElementState *elementState = findState(state, element.id);
                   elementState != nullptr && elementState->surface == surface && elementState->validity == Types::ValueValidity::Valid)
                {
                    const bool previousKnown = elementState->validity == Types::ValueValidity::Valid;
                    elementState->validity = Types::ValueValidity::Unavailable;
                    state.appendEvent({
                        .timestamp = now(),
                        .kind = Types::EventKind::ElementInvalidated,
                        .cause = Types::EventCause::FocusLost,
                        .data =
                            Types::ElementEvent{
                                .id = element.id,
                                .value = elementState->value,
                                .previousValue = elementState->value,
                                .previousKnown = previousKnown,
                            },
                    });
                }
            }
        }

        attachment.windowMessages.pendingHighSurrogate = 0;

        auto &coordinator = attachment.keyboardTransitions;
        for(KeyboardTransition &transition : coordinator.rawTransitions)
        {
            if(transition.surface == surface)
            {
                transition = {};
            }
        }
        coordinator.nextRawTransition = 0;

        const std::size_t queuedCount = coordinator.windowTransitionCount;
        const std::size_t oldHead = coordinator.windowTransitionHead;
        std::size_t keptCount = 0;
        for(std::size_t index = 0; index < queuedCount; ++index)
        {
            KeyboardTransition transition = coordinator.windowTransitions[(oldHead + index) % coordinator.windowTransitions.size()];
            if(transition.surface != surface)
            {
                coordinator.windowTransitions[keptCount++] = transition;
            }
        }
        coordinator.windowTransitionHead = 0;
        coordinator.windowTransitionCount = keptCount;
    }

    void publish(
        SystemState &state,
        Types::ElementId id,
        const Types::Value &value,
        bool relative,
        Types::Timestamp timestamp,
        Types::EventCause cause) noexcept
    {
        (void)Internal::BackendWriter{state}.report(id, value, relative, timestamp, cause, false);
    }

    /// ------------------------------------------------------------
    /// Keyboard mapping and fallback
    /// ------------------------------------------------------------

    [[nodiscard]] static std::uint32_t keyboardUsage(unsigned int scanCode, bool extended, bool extendedPause, unsigned int virtualKey) noexcept
    {
        if(virtualKey == VK_PAUSE || extendedPause)
        {
            return 0x48;
        }

        const std::uint32_t usage = keyboardUsageForScanCode(scanCode, extended, extendedPause);
        if(usage != 0 || extended || scanCode < 0x59)
        {
            return usage;
        }

        if(virtualKey != 0)
        {
            const UINT mapped = MapVirtualKeyW(virtualKey, MAPVK_VK_TO_VSC_EX);
            if(mapped != 0 && mapped != scanCode)
            {
                return keyboardUsage(mapped & 0xFFU, (mapped & 0xFF00U) == 0xE000U, false, virtualKey);
            }
        }
        return 0;
    }

    [[nodiscard]] std::uint32_t rawKeyboardUsage(const RAWKEYBOARD &keyboard) noexcept
    {
        if(keyboard.MakeCode != 0)
        {
            return keyboardUsage(
                static_cast<unsigned int>(keyboard.MakeCode) & 0xFFU,
                (keyboard.Flags & RI_KEY_E0) != 0,
                (keyboard.Flags & RI_KEY_E1) != 0,
                keyboard.VKey);
        }

        const UINT mapped = MapVirtualKeyW(keyboard.VKey, MAPVK_VK_TO_VSC_EX);
        if(mapped == 0)
        {
            return 0;
        }
        return keyboardUsage(mapped & 0xFFU, (mapped & 0xFF00U) == 0xE000U, false, keyboard.VKey);
    }

    void noteRawKeyboardTransition(
        AttachmentState &attachment,
        std::uint32_t usage,
        bool extended,
        bool pressed,
        std::uint32_t messageTime,
        Types::SurfaceId surface) noexcept
    {
        if(usage == 0)
        {
            return;
        }

        auto &transition = attachment.keyboardTransitions.rawTransitions[attachment.keyboardTransitions.nextRawTransition];
        transition = {
            .usage = usage,
            .messageTime = messageTime,
            .surface = surface,
            .extended = extended,
            .pressed = pressed,
            .valid = true,
        };
        attachment.keyboardTransitions.nextRawTransition =
            (attachment.keyboardTransitions.nextRawTransition + 1) % attachment.keyboardTransitions.rawTransitions.size();
    }

    void queueWindowKeyboardTransition(
        SystemState &state,
        AttachmentState &attachment,
        std::uint32_t usage,
        bool extended,
        bool pressed,
        std::uint32_t messageTime) noexcept
    {
        if(usage == 0 || attachment.system == nullptr)
        {
            return;
        }

        if(attachment.keyboardTransitions.windowTransitionCount == attachment.keyboardTransitions.windowTransitions.size())
        {
            ++state.health.totalDroppedEvents;
            ++state.pendingDroppedEvents;
            state.pendingDiscontinuity = true;
            return;
        }

        const std::size_t index = (attachment.keyboardTransitions.windowTransitionHead + attachment.keyboardTransitions.windowTransitionCount) %
                                  attachment.keyboardTransitions.windowTransitions.size();
        attachment.keyboardTransitions.windowTransitions[index] = {
            .usage = usage,
            .messageTime = messageTime,
            .surface = state.activeSurface,
            .captureDelay = 1,
            .extended = extended,
            .pressed = pressed,
            .valid = true,
        };
        ++attachment.keyboardTransitions.windowTransitionCount;
    }

    [[nodiscard]] static bool closeMessageTime(std::uint32_t left, std::uint32_t right) noexcept
    {
        constexpr std::uint32_t kDeduplicationWindowMilliseconds = 50;
        return std::min(left - right, right - left) <= kDeduplicationWindowMilliseconds;
    }

    [[nodiscard]] static bool matchesRawKeyboardTransition(AttachmentState &attachment, const KeyboardTransition &windowTransition) noexcept
    {
        for(KeyboardTransition &rawTransition : attachment.keyboardTransitions.rawTransitions)
        {
            if(!rawTransition.valid || rawTransition.matched || rawTransition.surface != windowTransition.surface ||
               rawTransition.usage != windowTransition.usage || rawTransition.extended != windowTransition.extended ||
               rawTransition.pressed != windowTransition.pressed || !closeMessageTime(rawTransition.messageTime, windowTransition.messageTime))
            {
                continue;
            }

            rawTransition.matched = true;
            return true;
        }
        return false;
    }

    [[nodiscard]] static bool hasKeyboardTransition(const SystemState &state, const KeyboardTransition &transition) noexcept
    {
        for(const Types::Event &event : state.pendingEvents)
        {
            if(event.kind != Types::EventKind::ElementChanged || event.surface != transition.surface)
            {
                continue;
            }

            const auto *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
            const Types::ElementInfo *element = elementEvent == nullptr ? nullptr : state.findElement(elementEvent->id);
            const bool *value = elementEvent == nullptr ? nullptr : std::get_if<bool>(&elementEvent->value);
            if(element != nullptr && value != nullptr && *value == transition.pressed && element->identity.standard.has_value() &&
               element->identity.standard->domain == Types::StandardDomain::Keyboard && element->identity.standard->code == transition.usage)
            {
                return true;
            }
        }
        return false;
    }

    GameWIP::Status::Types::Status processWindowKeyboardTransitions(SystemState &state, AttachmentState &attachment)
    {
        GameWIP::Status::Types::Status firstFailure{};
        const std::size_t queuedCount = attachment.keyboardTransitions.windowTransitionCount;
        for(std::size_t index = 0; index < queuedCount; ++index)
        {
            KeyboardTransition transition = attachment.keyboardTransitions.windowTransitions[attachment.keyboardTransitions.windowTransitionHead];
            attachment.keyboardTransitions.windowTransitionHead =
                (attachment.keyboardTransitions.windowTransitionHead + 1) % attachment.keyboardTransitions.windowTransitions.size();
            --attachment.keyboardTransitions.windowTransitionCount;

            if(matchesRawKeyboardTransition(attachment, transition) || hasKeyboardTransition(state, transition))
            {
                continue;
            }

            if(transition.captureDelay != 0)
            {
                --transition.captureDelay;
                const std::size_t tail =
                    (attachment.keyboardTransitions.windowTransitionHead + attachment.keyboardTransitions.windowTransitionCount) %
                    attachment.keyboardTransitions.windowTransitions.size();
                attachment.keyboardTransitions.windowTransitions[tail] = transition;
                ++attachment.keyboardTransitions.windowTransitionCount;
                continue;
            }

            DeviceBinding *keyboard = findDevice(attachment, Types::BackendKind::Win32WindowMessage, Types::DeviceCategory::Keyboard, 0);
            if(keyboard == nullptr)
            {
                addDevice(
                    state,
                    attachment,
                    Types::DeviceCategory::Keyboard,
                    0,
                    "Window Message Keyboard",
                    {},
                    true,
                    Types::SourceInfo{
                        .backend = Types::BackendKind::Win32WindowMessage,
                        .backendName = "Win32 Window Messages",
                        .active = true,
                        .categories = Types::DeviceCategory::Keyboard,
                    },
                    {},
                    Types::IdentityConfidence::None,
                    Types::DeviceOrigin::OperatingSystemService,
                    Types::DeviceCategory::Keyboard,
                    Types::ValueProvenance::NativeDecoded);
                keyboard = findDevice(attachment, Types::BackendKind::Win32WindowMessage, Types::DeviceCategory::Keyboard, 0);
            }

            if(keyboard == nullptr)
            {
                state.recordInvalidReport(
                    GameWIP::Status::Types::Code::NotFound,
                    "A queued keyboard transition has no registered keyboard device.",
                    Types::BackendKind::Win32WindowMessage);
                continue;
            }

            ElementBinding *element = nullptr;
            const GameWIP::Status::Types::Status elementStatus = findOrAddKeyboardElement(state, *keyboard, transition.usage, element);
            if(!elementStatus.ok())
            {
                if(elementStatus.code() == GameWIP::Status::Types::Code::NotFound)
                {
                    state.recordInvalidReport(
                        GameWIP::Status::Types::Code::NotFound,
                        "The Window keyboard descriptor is no longer registered.",
                        Types::BackendKind::Win32WindowMessage,
                        keyboard->id);
                }
                else if(firstFailure.ok())
                {
                    firstFailure = elementStatus;
                }
                continue;
            }

            const Types::SurfaceId previousSurface = state.activeSurface;
            state.activeSurface = transition.surface;
            publish(state, element->id, transition.pressed, false);
            state.activeSurface = previousSurface;
        }
        return firstFailure;
    }

    /// ------------------------------------------------------------
    /// Raw report capture
    /// ------------------------------------------------------------

    void appendRawReport(
        SystemState &state,
        Types::DeviceId device,
        Types::BackendKind backend,
        std::string_view sourcePersistentKey,
        std::span<const std::byte> bytes,
        std::span<const Types::HidFieldValue> fields) noexcept
    {
        Internal::BackendWriter{state}.appendRawReport(device, backend, sourcePersistentKey, bytes, fields);
    }

} // namespace GameWIP::Input::Platform::Win32
