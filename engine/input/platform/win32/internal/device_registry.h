/// @file device_registry.h
/// @brief Private Win32 bindings shared by independent and attached providers.
#pragma once

#include "input/standard.h"
#include "input/types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <windows.h>

namespace GameWIP::Input::Internal::Win32
{
    struct DeviceRegistry
    {
        // Element and device roles
        enum class ElementRole : std::uint8_t
        {
            Standard,
            MouseMovement,
            MouseWheel,
            MouseWheelTiltLeft,
            MouseWheelTiltRight,
            PointerPosition,
            LeftStick,
            RightStick,
            Trigger,
            NativeAxis,
            NativeButton,
            NativeSwitch
        };

        // Backend-to-Input bindings
        struct ElementBinding
        {
            Types::ElementId id{};
            ElementRole role = ElementRole::Standard;
            Types::StandardId standard{};
            Types::HidControlId hid{};
            std::uint32_t nativeIndex = 0;
        };

        struct DeviceBinding
        {
            // Generic source identity
            Types::DeviceCategory categories = Types::DeviceCategory::None;
            std::uint32_t nativeSlot = 0;
            void *nativeDevice = nullptr;

            // Published Input binding
            Types::DeviceId id{};
            bool connected = false;
            Types::BackendKind sourceBackend = Types::BackendKind::Synthetic;
            Types::ValueProvenance provenance = Types::ValueProvenance::NativeDecoded;
            std::string sourcePersistentKey{};
            std::vector<ElementBinding> elements{};
        };

        // Backend-local device bindings
        std::vector<DeviceBinding> devices{};
    };
} // namespace GameWIP::Input::Internal::Win32

namespace GameWIP::Input::Platform::Win32
{
    using ::GameWIP::Input::Internal::Win32::DeviceRegistry;
    using DeviceBinding = DeviceRegistry::DeviceBinding;
    using ElementBinding = DeviceRegistry::ElementBinding;
    using ElementRole = DeviceRegistry::ElementRole;
} // namespace GameWIP::Input::Platform::Win32
