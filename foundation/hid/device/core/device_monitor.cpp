/// @file device_monitor.cpp
/// @brief Runs HID discovery away from caller threads and publishes bounded snapshots.

#include "hid/device.h"

#include "base/thread_name.h"
#include "hid/device/internal/device_monitor_state.h"
#include "hid/device/platform/backend.h"

#include <memory>
#include <new>
#include <stop_token>
#include <string_view>
#include <utility>

namespace GameWIP::HID
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using DeviceListResult = GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>>;
        using MonitorResult = GameWIP::Status::Types::Result<std::unique_ptr<Platform::NativeDeviceMonitor>>;

        [[nodiscard]] Status failure(Code code, std::string_view message = {}) noexcept
        {
            return Status::withDiagnostic(code, message);
        }

        void publishFailure(Internal::DeviceMonitorState &state, const Status &status) noexcept
        {
            std::lock_guard lock(state.mutex);
            state.failure = status;
            state.failureReady = true;
        }

        void publishSnapshot(Internal::DeviceMonitorState &state, const std::stop_token &stopToken) noexcept
        {
            if(stopToken.stop_requested())
            {
                return;
            }

            DeviceListResult devices = enumerateDevices();
            if(!devices.ok())
            {
                publishFailure(state, devices.status());
                return;
            }

            std::lock_guard lock(state.mutex);
            if(stopToken.stop_requested())
            {
                return;
            }

            state.snapshot = std::move(devices).value();
            state.snapshotReady = true;
        }

        void runMonitor(Internal::DeviceMonitorState &state, const std::stop_token &stopToken) noexcept
        {
            GameWIP::Base::setCurrentThreadName("HID Monitor");

            // Register before the initial scan so device changes during discovery remain observable.
            MonitorResult nativeMonitorResult = Platform::openDeviceMonitor();
            std::unique_ptr<Platform::NativeDeviceMonitor> nativeMonitor{};
            if(nativeMonitorResult.ok())
            {
                nativeMonitor = std::move(nativeMonitorResult).value();
            }
            else
            {
                publishFailure(state, nativeMonitorResult.status());
                publishSnapshot(state, stopToken);
                return;
            }

            publishSnapshot(state, stopToken);

            while(!stopToken.stop_requested())
            {
                if(nativeMonitor != nullptr)
                {
                    const auto changed = nativeMonitor->waitForChange(stopToken);
                    if(stopToken.stop_requested())
                    {
                        break;
                    }

                    if(!changed.ok())
                    {
                        // Refresh once after a monitor failure, then stop instead of polling for changes.
                        publishFailure(state, changed.status());
                        publishSnapshot(state, stopToken);
                        return;
                    }
                    else if(!changed.value())
                    {
                        continue;
                    }
                }
                if(!stopToken.stop_requested())
                {
                    publishSnapshot(state, stopToken);
                }
            }
        }
    } // namespace

    DeviceMonitor::DeviceMonitor() noexcept = default;

    DeviceMonitor::~DeviceMonitor()
    {
        close();
    }

    DeviceMonitor::DeviceMonitor(DeviceMonitor &&) noexcept = default;

    DeviceMonitor &DeviceMonitor::operator=(DeviceMonitor &&) noexcept = default;

    GameWIP::Status::Types::Result<void> DeviceMonitor::open() noexcept
    {
        using VoidResult = GameWIP::Status::Types::Result<void>;

        if(isOpen())
        {
            return VoidResult::failure(failure(Code::AlreadyOpen));
        }

        close();
        try
        {
            auto state = std::make_unique<Internal::DeviceMonitorState>();
            state->open = true;
            state->worker = std::jthread(
                [monitorState = state.get()](const std::stop_token &stopToken)
                {
                    runMonitor(*monitorState, stopToken);
                });
            state_ = std::move(state);
            return VoidResult::success();
        }
        catch(const std::bad_alloc &)
        {
            return VoidResult::failure(failure(Code::OutOfMemory));
        }
        catch(...)
        {
            return VoidResult::failure(failure(Code::NativeFailure, "The HID discovery worker could not be started."));
        }
    }

    void DeviceMonitor::close() noexcept
    {
        if(state_ == nullptr)
        {
            return;
        }

        std::unique_ptr<Internal::DeviceMonitorState> state = std::move(state_);
        {
            std::lock_guard lock(state->mutex);
            state->open = false;
        }
        state->worker.request_stop();
        if(state->worker.joinable())
        {
            state->worker.join();
        }
    }

    GameWIP::Status::Types::Result<bool> DeviceMonitor::poll(std::vector<Types::DeviceInfo> &destination) noexcept
    {
        using PollResult = GameWIP::Status::Types::Result<bool>;

        if(state_ == nullptr)
        {
            return PollResult::failure(failure(Code::NotOpen));
        }

        std::lock_guard lock(state_->mutex);
        if(!state_->open)
        {
            return PollResult::failure(failure(Code::NotOpen));
        }
        if(state_->failureReady)
        {
            state_->failureReady = false;
            return PollResult::failure(std::move(state_->failure));
        }
        if(!state_->snapshotReady)
        {
            return PollResult::success(false);
        }

        destination.swap(state_->snapshot);
        // The vector previously owned by the caller is no longer needed by the monitor.
        std::vector<Types::DeviceInfo>{}.swap(state_->snapshot);
        state_->snapshotReady = false;
        return PollResult::success(true);
    }

    bool DeviceMonitor::isOpen() const noexcept
    {
        if(state_ == nullptr)
        {
            return false;
        }

        std::lock_guard lock(state_->mutex);
        return state_->open;
    }
} // namespace GameWIP::HID
