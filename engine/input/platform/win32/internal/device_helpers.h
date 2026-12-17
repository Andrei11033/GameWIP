/// @file device_helpers.h
/// @brief Shared private helpers for Win32 device registration.

#pragma once

#include "input/platform/win32/internal/attachment_state.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GameWIP::Input::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Status, clock, and window helpers
    /// ------------------------------------------------------------

    [[nodiscard]] GameWIP::Status::Types::Status status(Code code) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status nativeStatus(
        std::uint32_t code,
        GameWIP::Status::Types::NativeCodeDomain domain = GameWIP::Status::Types::NativeCodeDomain::Win32Error) noexcept;
    [[nodiscard]] Types::Timestamp now() noexcept;
    [[nodiscard]] std::uint64_t surfaceValue(const void *windowHandle) noexcept;

    /// ------------------------------------------------------------
    /// Device and element lookup
    /// ------------------------------------------------------------

    [[nodiscard]] Types::ElementState *findState(SystemState &state, Types::ElementId id) noexcept;
    [[nodiscard]] Types::ElementInfo *findElement(SystemState &state, Types::ElementId id) noexcept;
    [[nodiscard]] DeviceBinding *findDevice(
        DeviceRegistry &registry,
        Types::BackendKind backend,
        Types::DeviceCategory category,
        std::uint32_t slot) noexcept;
    [[nodiscard]] DeviceBinding *findNativeDevice(DeviceRegistry &registry, Types::BackendKind backend, void *nativeDevice) noexcept;
    [[nodiscard]] ElementBinding *findHidElement(DeviceBinding &device, Types::HidControlId hid) noexcept;
    [[nodiscard]] ElementBinding *findRole(DeviceBinding &device, ElementRole role) noexcept;
    [[nodiscard]] ElementBinding *standardElement(DeviceBinding &device, Types::StandardId standard) noexcept;

    /// ------------------------------------------------------------
    /// Attachment validation
    /// ------------------------------------------------------------

    [[nodiscard]] GameWIP::Status::Types::Status checkAttached(const AttachmentState &attachment) noexcept;

    /// ------------------------------------------------------------
    /// Device state and registration
    /// ------------------------------------------------------------

    void invalidateDevice(SystemState &state, DeviceRegistry &registry, DeviceBinding &device, Types::EventCause cause) noexcept;
    void reconnectDevice(SystemState &state, DeviceRegistry &registry, DeviceBinding &device) noexcept;
    Types::ElementId addElement(
        SystemState &state,
        Types::DeviceInfo &device,
        DeviceBinding &binding,
        std::string name,
        std::string key,
        std::optional<Types::StandardId> standard,
        Types::ValueKind kind,
        Types::ReportingMode reporting,
        std::vector<Types::ComponentInfo> components,
        ElementRole role,
        Types::ControlCategory categories = Types::ControlCategory::None,
        std::optional<Types::HidControlId> hid = std::nullopt);
    [[nodiscard]] GameWIP::Status::Types::Status findOrAddKeyboardElement(
        SystemState &state,
        DeviceBinding &binding,
        std::uint32_t usage,
        ElementBinding *&outElement) noexcept;
    void addDevice(
        SystemState &state,
        DeviceRegistry &registry,
        Types::DeviceCategory category,
        std::uint32_t slot,
        std::string name,
        std::string manufacturer,
        bool connected,
        Types::SourceInfo source = {},
        std::string_view logicalPersistentKey = {},
        Types::IdentityConfidence logicalIdentityConfidence = Types::IdentityConfidence::None,
        Types::DeviceOrigin origin = Types::DeviceOrigin::Physical,
        Types::DeviceCategory standardControls = Types::DeviceCategory::None,
        Types::ValueProvenance provenance = Types::ValueProvenance::NativeDecoded);

    /// ------------------------------------------------------------
    /// Logical device registration
    /// ------------------------------------------------------------

    void appendDeviceEvent(
        SystemState &state,
        Types::EventKind kind,
        Types::EventCause cause,
        Types::DeviceId device,
        std::uint64_t revision) noexcept;
    [[nodiscard]] Types::DeviceInfo *findLogicalDevice(SystemState &state, std::string_view persistentKey) noexcept;
    void publishDeviceRegistration(
        SystemState &state,
        const Types::DeviceInfo &descriptor,
        bool newLogicalDevice,
        bool logicalWasConnected,
        bool connected) noexcept;

    /// ------------------------------------------------------------
    /// Element descriptor helpers
    /// ------------------------------------------------------------

    [[nodiscard]] std::string standardKey(Types::StandardId standard);
    [[nodiscard]] Types::NumericInfo numericInfo(
        Types::NumericStorage storage,
        std::optional<Types::Scalar> minimum,
        std::optional<Types::Scalar> maximum,
        Types::Unit unit) noexcept;
    [[nodiscard]] Types::ComponentInfo component(std::uint8_t index, std::string_view name, Types::NumericInfo numeric);
} // namespace GameWIP::Input::Platform::Win32
