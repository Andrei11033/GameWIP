/// @file provider.cpp
/// @brief Captures Windows Precision Touchpad pointer reports.

#include "base/thread_name.h"

#include "input/internal/decoder_state.h"
#include "input/platform/win32/internal/attachment_state.h"
#include "input/platform/win32/internal/device_helpers.h"
#include "input/platform/win32/internal/device_metadata.h"
#include "input/platform/win32/internal/device_registration.h"
#include "input/platform/win32/internal/unicode.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GameWIP::Input::Platform::Win32
{
    namespace
    {
        using GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32::PrecisionTouchpadApi;
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        constexpr std::uint32_t kTouchpadPointerType = static_cast<std::uint32_t>(PT_TOUCHPAD);
        constexpr std::uint32_t kMaximumPressure = 1024; // Windows uses a 0..1024 pressure scale.
        constexpr std::size_t kMaximumContactSlots = 64;
        constexpr std::uint32_t kMaximumPointerDevices = 256;

        template <typename Function> [[nodiscard]] Function resolveFunction(HMODULE module, const char *name, WORD ordinal = 0) noexcept
        {
            FARPROC address = GetProcAddress(module, name);
            if(address == nullptr && ordinal != 0)
            {
                address = GetProcAddress(module, MAKEINTRESOURCEA(ordinal));
            }
            if(address == nullptr)
            {
                return nullptr;
            }

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcast-function-type"
#endif
            // GetProcAddress returns FARPROC; callers provide the symbol's actual signature.
            const Function function = reinterpret_cast<Function>(address); // NOLINT(bugprone-bitwise-pointer-cast)
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
            return function;
        }

        [[nodiscard]] bool isEnabled(const AttachmentState &attachment) noexcept
        {
            return attachment.precisionTouchpad.enabled && attachment.precisionTouchpad.api.windowRegistered;
        }

        [[nodiscard]] PrecisionTouchpadDevice *findTouchpad(AttachmentState &attachment, HANDLE nativeDevice) noexcept
        {
            const auto touchpad = std::find_if(
                attachment.precisionTouchpad.devices.begin(),
                attachment.precisionTouchpad.devices.end(),
                [nativeDevice](const PrecisionTouchpadDevice &candidate)
                {
                    return candidate.nativeDevice == nativeDevice;
                });
            return touchpad == attachment.precisionTouchpad.devices.end() ? nullptr : &*touchpad;
        }

        [[nodiscard]] DeviceBinding *findTouchpadBinding(AttachmentState &attachment, HANDLE nativeDevice) noexcept
        {
            return findNativeDevice(attachment, Types::BackendKind::Win32PrecisionTouchpad, nativeDevice);
        }

        [[nodiscard]] std::string pointerDeviceName(const POINTER_DEVICE_INFO &info)
        {
            const auto end = std::find(std::begin(info.productString), std::end(info.productString), L'\0');
            if(end == std::begin(info.productString))
            {
                return "Precision Touchpad";
            }
            return wideToUtf8(std::wstring_view{info.productString, static_cast<std::size_t>(end - std::begin(info.productString))});
        }

        [[nodiscard]] PrecisionTouchpadDevice *registerTouchpad(
            SystemState &state,
            AttachmentState &attachment,
            const PrecisionTouchpadDiscoveredDevice &discoveredDevice)
        {
            const HANDLE nativeDevice = discoveredDevice.nativeDevice;
            if(nativeDevice == nullptr)
            {
                return nullptr;
            }

            if(PrecisionTouchpadDevice *existing = findTouchpad(attachment, nativeDevice); existing != nullptr)
            {
                if(DeviceBinding *binding = findTouchpadBinding(attachment, nativeDevice); binding != nullptr)
                {
                    reconnectDevice(state, attachment, *binding);
                }
                return existing;
            }

            if(attachment.precisionTouchpad.nextDeviceSlot == 0 || state.nextDeviceSlot == 0)
            {
                state.recordBackendFailure(
                    Types::BackendKind::Win32PrecisionTouchpad,
                    std::nullopt,
                    "Precision Touchpad device limit reached",
                    Status(Code::SizeLimitExceeded));
                return nullptr;
            }

            const std::uint32_t slot = attachment.precisionTouchpad.nextDeviceSlot;
            const std::string &name = discoveredDevice.name;
            const std::string &devicePath = discoveredDevice.devicePath;
            const std::string interfaceKey = devicePath.empty() ? std::string{} : "win32:device:path:" + devicePath;
            const std::string &containerKey = discoveredDevice.containerKey;
            const std::string logicalKey = containerKey.empty() ? interfaceKey : containerKey;
            const Types::IdentityConfidence sourceConfidence =
                interfaceKey.empty() ? Types::IdentityConfidence::None : Types::IdentityConfidence::ConnectionPath;
            const Types::IdentityConfidence logicalConfidence = containerKey.empty() ? sourceConfidence : Types::IdentityConfidence::DeviceUnique;
            const std::string sourceKey = devicePath.empty()
                                              ? std::format("win32:precision-touchpad:{}:{}", state.nextDeviceSlot, surfaceValue(nativeDevice))
                                              : "win32:precision-touchpad:path:" + devicePath;

            attachment.precisionTouchpad.devices.reserve(attachment.precisionTouchpad.devices.size() + 1U);
            attachment.precisionTouchpad.devices.push_back({
                .nativeDevice = nativeDevice,
                .slot = slot,
                .maximumContacts = discoveredDevice.maximumContacts,
            });

            try
            {
                addDevice(
                    state,
                    attachment,
                    Types::DeviceCategory::TouchSurface,
                    slot,
                    name,
                    {},
                    true,
                    Types::SourceInfo{
                        .backend = Types::BackendKind::Win32PrecisionTouchpad,
                        .backendName = "Windows Precision Touchpad",
                        .active = true,
                        .persistentKey = sourceKey,
                        .transportLocator = devicePath,
                        .identityConfidence = sourceConfidence,
                        .categories = Types::DeviceCategory::TouchSurface,
                    },
                    logicalKey,
                    logicalConfidence,
                    Types::DeviceOrigin::Physical,
                    Types::DeviceCategory::None,
                    Types::ValueProvenance::NativeDecoded);
                attachment.devices.back().nativeDevice = nativeDevice;
                ++attachment.precisionTouchpad.nextDeviceSlot;
                return &attachment.precisionTouchpad.devices.back();
            }
            catch(...)
            {
                attachment.precisionTouchpad.devices.pop_back();
                throw;
            }
        }

        [[nodiscard]] Types::ComponentInfo touchpadPositionComponent(std::uint8_t index, std::string_view name)
        {
            Types::NumericInfo numeric = numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Metre);
            numeric.unitExponent = -5; // Windows reports this position in hundredths of a millimetre.
            return component(index, name, numeric);
        }

        [[nodiscard]] PrecisionTouchpadContact *addContact(
            SystemState &state,
            AttachmentState &attachment,
            PrecisionTouchpadDevice &touchpad,
            DeviceBinding &binding,
            std::uint32_t pointerId)
        {
            const std::size_t deviceIndex = state.findDeviceIndex(binding.id);
            if(deviceIndex == state.devices.size())
            {
                return nullptr;
            }

            Types::DeviceInfo &descriptor = state.devices[deviceIndex];
            DeviceRegistrationRollback registration{state, attachment};
            const std::size_t initialContactCount = touchpad.contacts.size();
            try
            {
                registration.saveMergedDevice(descriptor);
                touchpad.contacts.reserve(initialContactCount + 1U);

                PrecisionTouchpadContact contact{
                    .pointerId = pointerId,
                    .slot = static_cast<std::uint32_t>(initialContactCount),
                };
                const std::string contactKey = "contact:" + std::to_string(contact.slot);
                const std::string contactName = "Contact " + std::to_string(contact.slot + 1U);
                const auto add = [&](std::string_view label,
                                     std::string_view suffix,
                                     Types::ValueKind kind,
                                     std::vector<Types::ComponentInfo> components,
                                     ElementRole role)
                {
                    return addElement(
                        state,
                        descriptor,
                        binding,
                        contactName + " " + std::string(label),
                        contactKey + ":" + std::string(suffix),
                        std::nullopt,
                        kind,
                        Types::ReportingMode::Absolute,
                        std::move(components),
                        role);
                };

                contact.activeElement = add("Active", "active", Types::ValueKind::Boolean, {}, ElementRole::NativeButton);

                const Types::NumericInfo unsignedCount =
                    numericInfo(Types::NumericStorage::Unsigned32, Types::Scalar{std::uint64_t{0}}, {}, Types::Unit::Count);
                contact.pointerIdElement =
                    add("Pointer ID",
                        "pointer-id",
                        Types::ValueKind::UnsignedInteger,
                        {component(0, "Value", unsignedCount)},
                        ElementRole::NativeAxis);
                contact.frameIdElement =
                    add("Frame ID", "frame-id", Types::ValueKind::UnsignedInteger, {component(0, "Value", unsignedCount)}, ElementRole::NativeAxis);
                contact.flagsElement =
                    add("Pointer Flags",
                        "pointer-flags",
                        Types::ValueKind::UnsignedInteger,
                        {component(0, "Value", unsignedCount)},
                        ElementRole::NativeAxis);
                contact.positionElement =
                    add("Position",
                        "position",
                        Types::ValueKind::Vector2I64,
                        {touchpadPositionComponent(0, "X"), touchpadPositionComponent(1, "Y")},
                        ElementRole::NativeAxis);

                const Types::NumericInfo pixelCoordinate = numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel);
                contact.contactTopLeftElement =
                    add("Contact Top Left",
                        "contact-top-left",
                        Types::ValueKind::Vector2I64,
                        {component(0, "X", pixelCoordinate), component(1, "Y", pixelCoordinate)},
                        ElementRole::NativeAxis);
                contact.contactBottomRightElement =
                    add("Contact Bottom Right",
                        "contact-bottom-right",
                        Types::ValueKind::Vector2I64,
                        {component(0, "X", pixelCoordinate), component(1, "Y", pixelCoordinate)},
                        ElementRole::NativeAxis);

                const Types::NumericInfo orientation = numericInfo(
                    Types::NumericStorage::Unsigned32,
                    Types::Scalar{std::uint64_t{0}},
                    Types::Scalar{std::uint64_t{359}},
                    Types::Unit::Degree);
                contact.orientationElement =
                    add("Orientation",
                        "orientation",
                        Types::ValueKind::UnsignedInteger,
                        {component(0, "Value", orientation)},
                        ElementRole::NativeAxis);
                // Windows reports pressure on a 0..1024 range; numericInfo marks it as unipolar.
                const Types::NumericInfo pressure = numericInfo(
                    Types::NumericStorage::Unsigned32,
                    Types::Scalar{std::uint64_t{0}},
                    Types::Scalar{static_cast<std::uint64_t>(kMaximumPressure)},
                    Types::Unit::Unspecified);
                contact.pressureElement =
                    add("Pressure", "pressure", Types::ValueKind::UnsignedInteger, {component(0, "Value", pressure)}, ElementRole::NativeAxis);

                touchpad.contacts.push_back(contact);
                descriptor.descriptorRevision = ++state.deviceRevision;
                appendDeviceEvent(
                    state,
                    Types::EventKind::DeviceChanged,
                    Types::EventCause::SourceChanged,
                    descriptor.id,
                    descriptor.descriptorRevision);
                Internal::processDecodersImmediately(state);
                return &touchpad.contacts.back();
            }
            catch(...)
            {
                touchpad.contacts.resize(initialContactCount);
                registration.restore();
                throw;
            }
        }

        [[nodiscard]] PrecisionTouchpadContact *findContact(PrecisionTouchpadDevice &touchpad, std::uint32_t pointerId) noexcept
        {
            const auto contact = std::find_if(
                touchpad.contacts.begin(),
                touchpad.contacts.end(),
                [pointerId](const PrecisionTouchpadContact &candidate)
                {
                    return candidate.pointerId == pointerId;
                });
            return contact == touchpad.contacts.end() ? nullptr : &*contact;
        }

        [[nodiscard]] PrecisionTouchpadContact *findReusableContact(PrecisionTouchpadDevice &touchpad) noexcept
        {
            const auto contact = std::find_if(
                touchpad.contacts.begin(),
                touchpad.contacts.end(),
                [](const PrecisionTouchpadContact &candidate)
                {
                    return !candidate.active && candidate.pointerId == 0;
                });
            return contact == touchpad.contacts.end() ? nullptr : &*contact;
        }

        void releaseContact(SystemState &state, PrecisionTouchpadContact &contact) noexcept
        {
            if(contact.active)
            {
                publish(state, contact.activeElement, false, false);
            }
            contact.active = false;
            contact.pointerId = 0;
        }

        void recordPointerFailure(SystemState &state, std::string_view context, DWORD error) noexcept
        {
            state.recordBackendFailure(
                Types::BackendKind::Win32PrecisionTouchpad,
                std::nullopt,
                context,
                GameWIP::Status::Types::Status::withDiagnostic(
                    Code::NativeFailure,
                    GameWIP::Status::Types::NativeCode{
                        .domain = GameWIP::Status::Types::NativeCodeDomain::Win32Error,
                        .value = static_cast<std::int64_t>(error),
                    }));
        }

        class TouchpadThreadRegistration final
        {
        public:
            explicit TouchpadThreadRegistration(PrecisionTouchpadApi::RegisterThreadFunction registerThread) noexcept
                : registerThread_(registerThread)
            {
            }

            ~TouchpadThreadRegistration()
            {
                static_cast<void>(release());
            }

            TouchpadThreadRegistration(const TouchpadThreadRegistration &) = delete;
            TouchpadThreadRegistration &operator=(const TouchpadThreadRegistration &) = delete;

            [[nodiscard]] bool acquire(DWORD &outError) noexcept
            {
                if(registerThread_ == nullptr)
                {
                    outError = ERROR_CALL_NOT_IMPLEMENTED;
                    return false;
                }
                if(registerThread_(TRUE) == FALSE)
                {
                    outError = GetLastError();
                    return false;
                }

                registered_ = true;
                return true;
            }

            [[nodiscard]] DWORD release() noexcept
            {
                if(!registered_)
                {
                    return ERROR_SUCCESS;
                }

                registered_ = false;
                return registerThread_(FALSE) == FALSE ? GetLastError() : ERROR_SUCCESS;
            }

        private:
            PrecisionTouchpadApi::RegisterThreadFunction registerThread_ = nullptr;
            bool registered_ = false;
        };

        [[nodiscard]] bool enumeratePrecisionTouchpads(
            const PrecisionTouchpadApi &api,
            std::vector<PrecisionTouchpadDiscoveredDevice> &outDevices,
            DWORD &outError) noexcept
        {
            if(api.getPointerDevices == nullptr || api.registerThread == nullptr)
            {
                outDevices.clear();
                return true;
            }

            TouchpadThreadRegistration registration{api.registerThread};
            if(!registration.acquire(outError))
            {
                return false;
            }

            try
            {
                UINT32 deviceCount = 0;
                if(api.getPointerDevices(&deviceCount, nullptr) == FALSE && GetLastError() != ERROR_INSUFFICIENT_BUFFER)
                {
                    outError = GetLastError();
                    return false;
                }
                if(deviceCount > kMaximumPointerDevices)
                {
                    outError = ERROR_BUFFER_OVERFLOW;
                    return false;
                }

                std::vector<POINTER_DEVICE_INFO> nativeDevices(deviceCount);
                const UINT32 allocatedDeviceCount = deviceCount;
                if(deviceCount != 0 && api.getPointerDevices(&deviceCount, nativeDevices.data()) == FALSE)
                {
                    outError = GetLastError();
                    return false;
                }
                if(deviceCount > allocatedDeviceCount)
                {
                    outError = ERROR_BUFFER_OVERFLOW;
                    return false;
                }

                outDevices.clear();
                outDevices.reserve(deviceCount);
                for(std::size_t index = 0; index < deviceCount; ++index)
                {
                    const POINTER_DEVICE_INFO &nativeDevice = nativeDevices[index];
                    if(nativeDevice.pointerDeviceType != POINTER_DEVICE_TYPE_TOUCH_PAD)
                    {
                        continue;
                    }

                    std::wstring nativePath;
                    PrecisionTouchpadDiscoveredDevice device{};
                    device.nativeDevice = nativeDevice.device;
                    device.maximumContacts = nativeDevice.maxActiveContacts;
                    device.name = pointerDeviceName(nativeDevice);
                    device.devicePath = rawDeviceName(device.nativeDevice, &nativePath);
                    device.containerKey = containerPersistentKey(nativePath);
                    outDevices.push_back(std::move(device));
                }

                outError = registration.release();
                return outError == ERROR_SUCCESS;
            }
            catch(const std::bad_alloc &)
            {
                outError = ERROR_NOT_ENOUGH_MEMORY;
                return false;
            }
            catch(...)
            {
                outError = ERROR_GEN_FAILURE;
                return false;
            }
        }

        void runPrecisionTouchpadDiscovery(PrecisionTouchpadState &touchpad, PrecisionTouchpadApi api, const std::stop_token &stopToken) noexcept
        {
            GameWIP::Base::setCurrentThreadName("Touchpad Scan");

            std::vector<PrecisionTouchpadDiscoveredDevice> devices{};
            std::unique_lock lock{touchpad.discoveryMutex};
            while(!stopToken.stop_requested())
            {
                touchpad.discoveryCondition.wait(
                    lock,
                    stopToken,
                    [&touchpad]
                    {
                        return touchpad.discoveryRequested;
                    });
                if(stopToken.stop_requested())
                {
                    break;
                }
                touchpad.discoveryRequested = false;
                lock.unlock();

                DWORD error = ERROR_SUCCESS;
                const bool succeeded = enumeratePrecisionTouchpads(api, devices, error);

                lock.lock();
                if(stopToken.stop_requested())
                {
                    break;
                }
                if(succeeded)
                {
                    touchpad.pendingDevices.swap(devices);
                }
                else
                {
                    touchpad.pendingDevices.clear();
                }
                touchpad.discoveryError = error;
                touchpad.discoveryFailed = !succeeded;
                touchpad.discoveryReady.store(true, std::memory_order_release);
            }
        }
    } // namespace

    Status initializePrecisionTouchpad(AttachmentState &attachment) noexcept
    {
        if(!attachment.precisionTouchpad.enabled)
        {
            return {};
        }

        const HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if(user32 == nullptr)
        {
            return Status(Code::Unsupported);
        }

        PrecisionTouchpadApi api{};
        api.registerWindow = resolveFunction<PrecisionTouchpadApi::RegisterWindowFunction>(user32, "RegisterTouchpadCapableWindow", 2689);
        api.registerThread = resolveFunction<PrecisionTouchpadApi::RegisterThreadFunction>(user32, "RegisterTouchpadCapableThread", 2688);
        api.getPointerInfo = resolveFunction<PrecisionTouchpadApi::GetPointerInfoFunction>(user32, "GetPointerInfo");
        api.getTouchpadInfo = resolveFunction<PrecisionTouchpadApi::GetTouchpadInfoFunction>(user32, "GetPointerTouchpadInfo", 2691);
        api.getPointerDevices = resolveFunction<PrecisionTouchpadApi::GetPointerDevicesFunction>(user32, "GetPointerDevices");
        if(api.registerWindow == nullptr || api.getPointerInfo == nullptr || api.getTouchpadInfo == nullptr)
        {
            return Status(Code::Unsupported);
        }

        const HWND window = reinterpret_cast<HWND>(attachment.windowHandle);
        if(api.registerWindow(window, TRUE) == FALSE)
        {
            return nativeStatus(GetLastError());
        }

        api.windowRegistered = true;
        attachment.precisionTouchpad.api = api;
        return {};
    }

    Status shutdownPrecisionTouchpad(AttachmentState &attachment) noexcept
    {
        PrecisionTouchpadState &touchpad = attachment.precisionTouchpad;
        if(touchpad.discoveryWorker.joinable())
        {
            touchpad.discoveryWorker.request_stop();
            touchpad.discoveryCondition.notify_all();
            touchpad.discoveryWorker.join();
        }
        {
            std::lock_guard lock{touchpad.discoveryMutex};
            touchpad.discoveryRequested = false;
            touchpad.pendingDevices.clear();
            touchpad.readyDevices.clear();
            touchpad.discoveryReady.store(false, std::memory_order_release);
        }

        PrecisionTouchpadApi &api = attachment.precisionTouchpad.api;
        if(api.windowRegistered)
        {
            if(api.registerWindow == nullptr || api.registerWindow(reinterpret_cast<HWND>(attachment.windowHandle), FALSE) == FALSE)
            {
                return nativeStatus(GetLastError());
            }
        }

        api = {};
        attachment.precisionTouchpad.devices.clear();
        return {};
    }

    Status startPrecisionTouchpadDiscovery(AttachmentState &attachment) noexcept
    {
        PrecisionTouchpadState &touchpad = attachment.precisionTouchpad;
        if(touchpad.api.getPointerDevices == nullptr || touchpad.api.registerThread == nullptr)
        {
            return {};
        }
        if(touchpad.discoveryWorker.joinable())
        {
            return Status(Code::AlreadyOpen);
        }

        try
        {
            touchpad.discoveryWorker = std::jthread(
                [&touchpad, api = touchpad.api](const std::stop_token &stopToken)
                {
                    runPrecisionTouchpadDiscovery(touchpad, api, stopToken);
                });
            requestPrecisionTouchpadRefresh(attachment);
            return {};
        }
        catch(const std::bad_alloc &)
        {
            return Status(Code::OutOfMemory);
        }
        catch(...)
        {
            return Status(Code::Unknown);
        }
    }

    void requestPrecisionTouchpadRefresh(AttachmentState &attachment) noexcept
    {
        PrecisionTouchpadState &touchpad = attachment.precisionTouchpad;
        if(!isEnabled(attachment) || !touchpad.discoveryWorker.joinable())
        {
            return;
        }

        {
            std::lock_guard lock{touchpad.discoveryMutex};
            touchpad.discoveryRequested = true;
        }
        touchpad.discoveryCondition.notify_one();
    }

    void capturePrecisionTouchpadDiscovery(SystemState &state, AttachmentState &attachment) noexcept
    {
        if(!isEnabled(attachment))
        {
            return;
        }

        PrecisionTouchpadState &discovery = attachment.precisionTouchpad;
        if(!discovery.discoveryReady.load(std::memory_order_acquire))
        {
            return;
        }

        DWORD discoveryError = ERROR_SUCCESS;
        bool discoveryFailed = false;
        {
            std::lock_guard lock{discovery.discoveryMutex};
            if(!discovery.discoveryReady.exchange(false, std::memory_order_acq_rel))
            {
                return;
            }
            discovery.readyDevices.swap(discovery.pendingDevices);
            discoveryError = discovery.discoveryError;
            discoveryFailed = discovery.discoveryFailed;
        }

        if(discoveryFailed)
        {
            recordPointerFailure(state, "Precision Touchpad device discovery failed", discoveryError);
            return;
        }

        for(const PrecisionTouchpadDiscoveredDevice &device : discovery.readyDevices)
        {
            try
            {
                static_cast<void>(registerTouchpad(state, attachment, device));
            }
            catch(const std::bad_alloc &)
            {
                recordPointerFailure(state, "Failed to register a Precision Touchpad device", ERROR_NOT_ENOUGH_MEMORY);
                return;
            }
            catch(...)
            {
                state.recordBackendFailure(
                    Types::BackendKind::Win32PrecisionTouchpad,
                    std::nullopt,
                    "Precision Touchpad device registration failed",
                    Status(Code::Unknown));
                return;
            }
        }

        for(PrecisionTouchpadDevice &touchpad : discovery.devices)
        {
            if(touchpad.nativeDevice == nullptr || std::any_of(
                                                       discovery.readyDevices.begin(),
                                                       discovery.readyDevices.end(),
                                                       [&touchpad](const PrecisionTouchpadDiscoveredDevice &device)
                                                       {
                                                           return device.nativeDevice == touchpad.nativeDevice;
                                                       }))
            {
                continue;
            }

            DeviceBinding *binding = findTouchpadBinding(attachment, touchpad.nativeDevice);
            if(binding != nullptr)
            {
                for(PrecisionTouchpadContact &contact : touchpad.contacts)
                {
                    releaseContact(state, contact);
                }
                invalidateDevice(state, attachment, *binding, Types::EventCause::Disconnected);
                binding->nativeDevice = nullptr;
            }
            touchpad.nativeDevice = nullptr;
        }
    }

    void processPrecisionTouchpadMessage(SystemState &state, AttachmentState &attachment, std::uint32_t message, std::uint64_t wParam) noexcept
    {
        if(!isEnabled(attachment))
        {
            return;
        }

        if(message == WM_KILLFOCUS || (message == WM_ACTIVATEAPP && wParam == 0))
        {
            for(PrecisionTouchpadDevice &touchpad : attachment.precisionTouchpad.devices)
            {
                for(PrecisionTouchpadContact &contact : touchpad.contacts)
                {
                    releaseContact(state, contact);
                }
            }
            return;
        }

        const std::uint32_t pointerId = static_cast<std::uint32_t>(LOWORD(static_cast<WPARAM>(wParam)));
        if(message == WM_POINTERCAPTURECHANGED)
        {
            for(PrecisionTouchpadDevice &touchpad : attachment.precisionTouchpad.devices)
            {
                if(touchpad.nativeDevice == nullptr)
                {
                    continue;
                }
                if(PrecisionTouchpadContact *contact = findContact(touchpad, pointerId); contact != nullptr)
                {
                    releaseContact(state, *contact);
                    return;
                }
            }
            return;
        }

        const bool pointerDown = message == WM_POINTERDOWN;
        const bool pointerUpdate = message == WM_POINTERUPDATE;
        const bool pointerUp = message == WM_POINTERUP;
        if(!pointerDown && !pointerUpdate && !pointerUp)
        {
            return;
        }

        POINTER_INFO pointerInfo{};
        if(attachment.precisionTouchpad.api.getPointerInfo == nullptr ||
           attachment.precisionTouchpad.api.getPointerInfo(pointerId, &pointerInfo) == FALSE)
        {
            recordPointerFailure(state, "GetPointerInfo failed for a pointer message", GetLastError());
            return;
        }
        if(static_cast<std::uint32_t>(pointerInfo.pointerType) != kTouchpadPointerType)
        {
            return;
        }

        POINTER_TOUCH_INFO touchInfo{};
        if(attachment.precisionTouchpad.api.getTouchpadInfo == nullptr ||
           attachment.precisionTouchpad.api.getTouchpadInfo(pointerId, &touchInfo) == FALSE)
        {
            recordPointerFailure(state, "GetPointerTouchpadInfo failed for a Precision Touchpad report", GetLastError());
            return;
        }

        try
        {
            PrecisionTouchpadDevice *touchpad = findTouchpad(attachment, pointerInfo.sourceDevice);
            if(touchpad == nullptr)
            {
                requestPrecisionTouchpadRefresh(attachment);
                return;
            }

            DeviceBinding *binding = findTouchpadBinding(attachment, pointerInfo.sourceDevice);
            if(binding == nullptr)
            {
                state.recordInvalidReport(
                    Code::NotFound,
                    "The Precision Touchpad device source is no longer registered.",
                    Types::BackendKind::Win32PrecisionTouchpad);
                return;
            }

            PrecisionTouchpadContact *contact = findContact(*touchpad, pointerId);
            if(contact == nullptr && pointerUp)
            {
                return;
            }
            if(contact == nullptr)
            {
                contact = findReusableContact(*touchpad);
                if(contact == nullptr)
                {
                    const std::size_t maximumContacts = touchpad->maximumContacts == 0
                                                            ? kMaximumContactSlots
                                                            : std::min<std::size_t>(touchpad->maximumContacts, kMaximumContactSlots);
                    if(touchpad->contacts.size() >= maximumContacts)
                    {
                        state.recordInvalidReport(
                            Code::SizeLimitExceeded,
                            "The touchpad exceeded the supported number of simultaneous contacts.",
                            Types::BackendKind::Win32PrecisionTouchpad);
                        return;
                    }
                    contact = addContact(state, attachment, *touchpad, *binding, pointerId);
                    if(contact == nullptr)
                    {
                        state.recordInvalidReport(
                            Code::NotFound,
                            "The Precision Touchpad source device is no longer available.",
                            Types::BackendKind::Win32PrecisionTouchpad);
                        return;
                    }
                }
                else
                {
                    contact->pointerId = pointerId;
                    contact->active = false;
                }
            }

            publish(state, contact->pointerIdElement, static_cast<std::uint64_t>(pointerId), false);
            publish(state, contact->frameIdElement, static_cast<std::uint64_t>(pointerInfo.frameId), false);
            publish(state, contact->flagsElement, static_cast<std::uint64_t>(pointerInfo.pointerFlags), false);
            publish(
                state,
                contact->positionElement,
                Types::Vector2I64{
                    static_cast<std::int64_t>(pointerInfo.ptHimetricLocation.x),
                    static_cast<std::int64_t>(pointerInfo.ptHimetricLocation.y)},
                false);

            if((touchInfo.touchMask & TOUCH_MASK_CONTACTAREA) != 0)
            {
                publish(
                    state,
                    contact->contactTopLeftElement,
                    Types::Vector2I64{static_cast<std::int64_t>(touchInfo.rcContactRaw.left), static_cast<std::int64_t>(touchInfo.rcContactRaw.top)},
                    false);
                publish(
                    state,
                    contact->contactBottomRightElement,
                    Types::Vector2I64{
                        static_cast<std::int64_t>(touchInfo.rcContactRaw.right),
                        static_cast<std::int64_t>(touchInfo.rcContactRaw.bottom)},
                    false);
            }
            if((touchInfo.touchMask & TOUCH_MASK_ORIENTATION) != 0)
            {
                publish(state, contact->orientationElement, static_cast<std::uint64_t>(touchInfo.orientation), false);
            }
            if((touchInfo.touchMask & TOUCH_MASK_PRESSURE) != 0)
            {
                publish(state, contact->pressureElement, static_cast<std::uint64_t>(touchInfo.pressure), false);
            }

            if(pointerUp)
            {
                releaseContact(state, *contact);
            }
            else if(!contact->active)
            {
                contact->active = true;
                publish(state, contact->activeElement, true, false);
            }
        }
        catch(const std::bad_alloc &)
        {
            recordPointerFailure(state, "Failed to store a Precision Touchpad report", ERROR_NOT_ENOUGH_MEMORY);
        }
        catch(...)
        {
            state.recordBackendFailure(
                Types::BackendKind::Win32PrecisionTouchpad,
                std::nullopt,
                "Precision Touchpad report processing failed",
                Status(Code::Unknown));
        }
    }
} // namespace GameWIP::Input::Platform::Win32
