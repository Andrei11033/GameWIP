/// @file monitor.cpp
/// @brief Watches Windows HID interface arrival and removal notifications.

#include "hid/device/platform/backend.h"

#include <memory>
#include <new>
#include <string_view>
#include <utility>

#include <windows.h>
#include <cfgmgr32.h>
#include <hidsdi.h>

namespace GameWIP::HID::Platform
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::NativeCode;
        using GameWIP::Status::Types::NativeCodeDomain;
        using GameWIP::Status::Types::Status;
        using MonitorResult = GameWIP::Status::Types::Result<std::unique_ptr<NativeDeviceMonitor>>;
        using WaitResult = GameWIP::Status::Types::Result<bool>;

        [[nodiscard]] Status failure(Code code, std::string_view message) noexcept
        {
            return Status::withDiagnostic(code, message);
        }

        [[nodiscard]] Status nativeFailure(Code code, DWORD error, std::string_view message) noexcept
        {
            return Status::withDiagnostic(code, NativeCode{NativeCodeDomain::Win32Error, error}, message);
        }

        class Win32DeviceMonitor final : public NativeDeviceMonitor
        {
        public:
            Win32DeviceMonitor(HANDLE event, HCMNOTIFICATION notification) noexcept
                : event_(event)
                , notification_(notification)
            {
            }

            ~Win32DeviceMonitor() override
            {
                if(notification_ != nullptr)
                {
                    static_cast<void>(CM_Unregister_Notification(notification_));
                }
                if(event_ != nullptr)
                {
                    static_cast<void>(CloseHandle(event_));
                }
            }

            [[nodiscard]] WaitResult waitForChange(std::stop_token stopToken) noexcept override
            {
                std::stop_callback wakeOnStop(
                    stopToken,
                    [event = event_]
                    {
                        static_cast<void>(SetEvent(event));
                    });
                if(stopToken.stop_requested())
                {
                    return WaitResult::success(false);
                }

                const DWORD result = WaitForSingleObject(event_, INFINITE);
                if(result == WAIT_OBJECT_0)
                {
                    return WaitResult::success(!stopToken.stop_requested());
                }

                return WaitResult::failure(nativeFailure(Code::NativeFailure, GetLastError(), "Waiting for Windows HID changes failed."));
            }

        private:
            HANDLE event_ = nullptr;
            HCMNOTIFICATION notification_ = nullptr;
        };

        DWORD CALLBACK notifyDeviceChange(
            HCMNOTIFICATION notification,
            PVOID context,
            CM_NOTIFY_ACTION action,
            PCM_NOTIFY_EVENT_DATA eventData,
            DWORD eventDataSize) noexcept
        {
            static_cast<void>(notification);
            static_cast<void>(action);
            static_cast<void>(eventData);
            static_cast<void>(eventDataSize);

            const auto event = static_cast<HANDLE>(context);
            static_cast<void>(SetEvent(event));
            return ERROR_SUCCESS;
        }
    } // namespace

    GameWIP::Status::Types::Result<std::unique_ptr<NativeDeviceMonitor>> openDeviceMonitor() noexcept
    {
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if(event == nullptr)
        {
            return MonitorResult::failure(nativeFailure(Code::NativeFailure, GetLastError(), "Creating the Windows HID notification event failed."));
        }

        GUID hidInterfaceClass{};
        HidD_GetHidGuid(&hidInterfaceClass);
        CM_NOTIFY_FILTER filter{};
        filter.cbSize = sizeof(filter);
        filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
        filter.u.DeviceInterface.ClassGuid = hidInterfaceClass;

        HCMNOTIFICATION notification = nullptr;
        const CONFIGRET registration = CM_Register_Notification(&filter, event, notifyDeviceChange, &notification);
        if(registration != CR_SUCCESS)
        {
            static_cast<void>(CloseHandle(event));
            return MonitorResult::failure(
                Status::withDiagnostic(
                    Code::NativeFailure,
                    NativeCode{NativeCodeDomain::Other, static_cast<std::int64_t>(registration)},
                    "Registering for Windows HID interface changes failed."));
        }

        try
        {
            return MonitorResult::success(std::make_unique<Win32DeviceMonitor>(event, notification));
        }
        catch(const std::bad_alloc &)
        {
            static_cast<void>(CM_Unregister_Notification(notification));
            static_cast<void>(CloseHandle(event));
            return MonitorResult::failure(failure(Code::OutOfMemory, "Allocating the Windows HID monitor failed."));
        }
        catch(...)
        {
            static_cast<void>(CM_Unregister_Notification(notification));
            static_cast<void>(CloseHandle(event));
            return MonitorResult::failure(failure(Code::Unknown, "Creating the Windows HID monitor failed."));
        }
    }
} // namespace GameWIP::HID::Platform
