/// @file monitor.cpp
/// @brief Watches Linux hidraw node creation and removal notifications.

#include "hid/device/platform/backend.h"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <string_view>

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>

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

        [[nodiscard]] Status nativeFailure(Code code, int error, std::string_view message) noexcept
        {
            return Status::withDiagnostic(code, NativeCode{NativeCodeDomain::Errno, error}, message);
        }

        class LinuxDeviceMonitor final : public NativeDeviceMonitor
        {
        public:
            LinuxDeviceMonitor(int descriptor, int stopDescriptor) noexcept
                : descriptor_(descriptor)
                , stopDescriptor_(stopDescriptor)
            {
            }

            ~LinuxDeviceMonitor() override
            {
                if(descriptor_ >= 0)
                {
                    static_cast<void>(::close(descriptor_));
                }
                if(stopDescriptor_ >= 0)
                {
                    static_cast<void>(::close(stopDescriptor_));
                }
            }

            [[nodiscard]] WaitResult waitForChange(std::stop_token stopToken) noexcept override
            {
                alignas(inotify_event) std::array<std::byte, 4096> events{};
                std::stop_callback wakeOnStop(
                    stopToken,
                    [descriptor = stopDescriptor_]
                    {
                        const std::uint64_t signal = 1;
                        ssize_t result = 0;
                        do
                        {
                            result = ::write(descriptor, &signal, sizeof(signal));
                        } while(result < 0 && errno == EINTR);
                    });
                if(stopToken.stop_requested())
                {
                    return WaitResult::success(false);
                }

                pollfd watches[] = {
                    {.fd = descriptor_, .events = POLLIN, .revents = 0},
                    {.fd = stopDescriptor_, .events = POLLIN, .revents = 0},
                };
                while(!stopToken.stop_requested())
                {
                    const int ready = ::poll(watches, 2, -1);
                    if(ready < 0)
                    {
                        if(errno == EINTR)
                        {
                            continue;
                        }
                        return WaitResult::failure(nativeFailure(Code::NativeFailure, errno, "Waiting for Linux HID changes failed."));
                    }
                    if((watches[1].revents & POLLIN) != 0 || stopToken.stop_requested())
                    {
                        return WaitResult::success(false);
                    }
                    if((watches[0].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
                    {
                        return WaitResult::failure(nativeFailure(Code::NativeFailure, EIO, "The Linux HID notification source stopped working."));
                    }
                    if((watches[1].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
                    {
                        return WaitResult::failure(nativeFailure(Code::NativeFailure, EIO, "The Linux HID stop event stopped working."));
                    }

                    bool deviceChangeObserved = false;
                    bool notificationSourceLost = false;
                    while(true)
                    {
                        const ssize_t bytesRead = ::read(descriptor_, events.data(), events.size());
                        if(bytesRead < 0)
                        {
                            if(errno == EINTR)
                            {
                                continue;
                            }
                            if(errno == EAGAIN)
                            {
                                break;
                            }
                            return WaitResult::failure(nativeFailure(Code::ReadFailed, errno, "Reading Linux HID change notifications failed."));
                        }
                        if(bytesRead == 0)
                        {
                            break;
                        }

                        std::size_t offset = 0;
                        const std::size_t byteCount = static_cast<std::size_t>(bytesRead);
                        while(offset + sizeof(inotify_event) <= byteCount)
                        {
                            const auto *event = reinterpret_cast<const inotify_event *>(events.data() + offset);
                            const std::size_t eventBytes = sizeof(inotify_event) + event->len;
                            if(eventBytes > byteCount - offset)
                            {
                                return WaitResult::failure(Status(Code::InvalidData));
                            }
                            if((event->mask & IN_Q_OVERFLOW) != 0 ||
                               (event->len != 0 && std::string_view(event->name, event->len).starts_with("hidraw")))
                            {
                                deviceChangeObserved = true;
                            }
                            if((event->mask & (IN_IGNORED | IN_DELETE_SELF | IN_MOVE_SELF)) != 0)
                            {
                                notificationSourceLost = true;
                            }
                            offset += eventBytes;
                        }

                        if(offset != byteCount)
                        {
                            return WaitResult::failure(Status(Code::InvalidData));
                        }
                    }

                    if(notificationSourceLost)
                    {
                        return WaitResult::failure(Status::withDiagnostic(Code::NativeFailure, "The Linux HID notification watch was removed."));
                    }
                    if(deviceChangeObserved)
                    {
                        return WaitResult::success(true);
                    }

                    watches[0].revents = 0;
                    watches[1].revents = 0;
                }

                return WaitResult::success(false);
            }

        private:
            int descriptor_ = -1;
            int stopDescriptor_ = -1;
        };
    } // namespace

    GameWIP::Status::Types::Result<std::unique_ptr<NativeDeviceMonitor>> openDeviceMonitor() noexcept
    {
        const int descriptor = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if(descriptor < 0)
        {
            return MonitorResult::failure(nativeFailure(Code::NativeFailure, errno, "Creating the Linux HID notification source failed."));
        }

        const int stopDescriptor = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if(stopDescriptor < 0)
        {
            const int error = errno;
            static_cast<void>(::close(descriptor));
            return MonitorResult::failure(nativeFailure(Code::NativeFailure, error, "Creating the Linux HID stop event failed."));
        }

        if(::inotify_add_watch(descriptor, "/dev", IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_ATTRIB) < 0)
        {
            const int error = errno;
            static_cast<void>(::close(descriptor));
            static_cast<void>(::close(stopDescriptor));
            return MonitorResult::failure(nativeFailure(Code::NativeFailure, error, "Watching Linux HID device nodes failed."));
        }

        try
        {
            return MonitorResult::success(std::make_unique<LinuxDeviceMonitor>(descriptor, stopDescriptor));
        }
        catch(const std::bad_alloc &)
        {
            static_cast<void>(::close(descriptor));
            static_cast<void>(::close(stopDescriptor));
            return MonitorResult::failure(Status(Code::OutOfMemory));
        }
        catch(...)
        {
            static_cast<void>(::close(descriptor));
            static_cast<void>(::close(stopDescriptor));
            return MonitorResult::failure(Status(Code::Unknown));
        }
    }
} // namespace GameWIP::HID::Platform
