/// @file state.h
/// @brief Private state owned by the Win32 HID backend.
#pragma once

#include "hid/device.h"
#include "hid/device/platform/win32/internal/raw_input_decoder.h"
#include "input/platform/win32/internal/device_registry.h"

#include <array>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace GameWIP::Input::Internal
{
    struct SystemState;
}

namespace GameWIP::Input::Internal::Backends::Hid::Win32
{
    using ::GameWIP::Input::Internal::Win32::DeviceRegistry;

    struct ElementBinding
    {
        Types::ElementId id{};
        std::uint32_t fieldIndex = 0;
        std::uint32_t valueIndex = 0;
        bool relative = false;
        bool valueIsUsageSelector = false;
    };

    struct ReportBinding
    {
        std::uint8_t reportId = 0;
        std::size_t elementOffset = 0;
        std::size_t elementCount = 0;
    };

    struct Device
    {
        std::string path{};
        GameWIP::HID::DeviceConnection connection{};
        GameWIP::HID::Platform::Win32::Internal::RawInputDecoder rawInputDecoder{};
        Types::DeviceId inputDevice{};
        std::string sourcePersistentKey{};
        std::array<std::uint64_t, 2> descriptorFingerprint{};
        bool connected = false;
        bool rawInputActive = false;

        std::vector<ElementBinding> elements{};
        std::vector<ReportBinding> reports{};
        std::vector<std::byte> reportBuffer{};
    };

    enum class OpenKind : std::uint8_t
    {
        DeviceConnection,
        RawInputDecoder,
    };

    struct OpenRequest
    {
        std::uint64_t id = 0;
        OpenKind kind = OpenKind::DeviceConnection;
        GameWIP::HID::Types::DeviceInfo device{};
    };

    struct OpenResult
    {
        std::uint64_t id = 0;
        OpenKind kind = OpenKind::DeviceConnection;
        GameWIP::HID::Types::DeviceInfo device{};
        std::string logicalPersistentKey{};
        GameWIP::Status::Types::Status status{};
        GameWIP::HID::DeviceConnection connection{};
        GameWIP::HID::Platform::Win32::Internal::RawInputDecoder rawInputDecoder{};
    };

    struct PendingOpen
    {
        std::uint64_t id = 0;
        OpenKind kind = OpenKind::DeviceConnection;
        std::string path{};
    };

    struct PendingRawInputReport
    {
        std::string path{};
        std::vector<std::byte> bytes{};
    };

    struct HidProviderState
    {
        static constexpr std::size_t kMaximumDevices = 64;
        static constexpr std::size_t kMaximumElementsPerDevice = 4096;
        static constexpr std::size_t kMaximumReportBytes = 65536;
        static constexpr std::size_t kMaximumPendingOpenRequests = 64;
        static constexpr std::size_t kMaximumPendingRawInputReports = 2048; ///< Bounds reports queued during asynchronous interface setup.
        static constexpr std::size_t kMaximumPendingRawInputBytes =
            std::size_t{16} * std::size_t{1024} * std::size_t{1024}; ///< Bounds queued report payload storage.

        ::GameWIP::Input::Internal::SystemState *systemState = nullptr;
        GameWIP::HID::DeviceMonitor monitor{};
        std::vector<GameWIP::HID::Types::DeviceInfo> discoveredDevices{};
        std::vector<Device> devices{};
        std::vector<GameWIP::HID::Types::DecodedInputValue> decodedValues{};
        std::vector<Types::HidFieldValue> fieldScratch{};
        std::vector<std::string> rawInputFailedPaths{};
        std::vector<PendingOpen> pendingOpenRequests{};
        std::vector<PendingRawInputReport> pendingRawInputReports{};
        std::size_t pendingRawInputBytes = 0;
        std::mutex openMutex{};
        std::condition_variable_any openCondition{};
        std::deque<OpenRequest> openRequests{};
        std::vector<OpenResult> openResults{};
        std::vector<OpenResult> readyOpenResults{};
        std::jthread openWorker{};
        std::size_t outstandingOpenRequests = 0;
        std::uint64_t nextOpenRequestId = 1;
        std::size_t nextDeviceIndex = 0;
        bool monitorEnabled = false;
        bool sizeLimitReported = false;
    };

    struct RawInputDevice
    {
        HANDLE nativeDevice = nullptr;
        GameWIP::HID::Types::DeviceInfo info{};
        std::uint64_t seenGeneration = 0;
    };

    /// @brief Window-bound Raw Input HID route owned by the HID backend.
    struct AttachmentState
    {
        static constexpr std::size_t kMaximumRegisteredCollections = 128;
        static constexpr std::size_t kMaximumDevices = 128;

        HidProviderState *provider = nullptr;
        HDEVNOTIFY deviceNotification = nullptr;
        HWND windowHandle = nullptr;
        bool enabled = false;
        std::array<std::pair<USHORT, USHORT>, kMaximumRegisteredCollections> registeredCollections{};
        std::size_t registeredCollectionCount = 0;
        std::uint64_t enumerationGeneration = 0;
        std::vector<RawInputDevice> devices{};
    };

    using HidElementBinding = ElementBinding;
    using HidReportBinding = ReportBinding;
    using HidProviderDevice = Device;
    using HidOpenKind = OpenKind;
    using HidOpenRequest = OpenRequest;
    using HidOpenResult = OpenResult;
    using PendingHidOpen = PendingOpen;
    using HidAttachmentState = AttachmentState;

    struct ProviderState : DeviceRegistry
    {
        using DeviceRegistry::DeviceBinding;
        using DeviceRegistry::ElementBinding;
        using DeviceRegistry::ElementRole;

        HidProviderState hid{};
    };
} // namespace GameWIP::Input::Internal::Backends::Hid::Win32

namespace GameWIP::Input::Platform::Win32
{
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidAttachmentState;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidElementBinding;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidOpenKind;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidOpenRequest;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidOpenResult;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidProviderDevice;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidProviderState;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::HidReportBinding;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::PendingHidOpen;
    using ::GameWIP::Input::Internal::Backends::Hid::Win32::PendingRawInputReport;
    using HidSystemProviderState = ::GameWIP::Input::Internal::Backends::Hid::Win32::ProviderState;
} // namespace GameWIP::Input::Platform::Win32
