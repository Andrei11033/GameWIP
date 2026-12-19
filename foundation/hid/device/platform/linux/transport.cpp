/// @file transport.cpp
/// @brief Linux hidraw discovery and report transport for HID devices.

#include "hid/device/platform/backend.h"

#include "hid/descriptor.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <linux/hidraw.h>
#include <limits>
#include <memory>
#include <poll.h>
#include <string>
#include <string_view>
#include <system_error>
#include <sys/ioctl.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace GameWIP::HID::Platform
{
    /// ------------------------------------------------------------
    /// Linux device and descriptor helpers
    /// ------------------------------------------------------------

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using InfoResult = GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>>;
        using OpenResult = GameWIP::Status::Types::Result<OpenedDevice>;
        using SizeResult = GameWIP::Status::Types::Result<std::size_t>;

        [[nodiscard]] Status failure(Code code, std::string_view message = {}) noexcept
        {
            return Status::withDiagnostic(code, message);
        }

        [[nodiscard]] Code errnoCode(int value) noexcept
        {
            switch(value)
            {
            case EACCES:
            case EPERM:
                return Code::PermissionDenied;
            case ENOENT:
            case ENODEV:
                return Code::NotFound;
            case EAGAIN:
                return Code::WouldBlock;
            case EINTR:
                return Code::Interrupted;
            case ENOMEM:
                return Code::OutOfMemory;
            default:
                return Code::NativeFailure;
            }
        }

        [[nodiscard]] Status nativeFailure(Code fallback, std::string_view operation) noexcept
        {
            const int error = errno;
            const Code code = errnoCode(error);
            return Status::withDiagnostic(
                code == Code::NativeFailure ? fallback : code,
                GameWIP::Status::Types::NativeCode{GameWIP::Status::Types::NativeCodeDomain::Errno, error},
                operation);
        }

        [[nodiscard]] std::string readTextFile(const std::filesystem::path &path)
        {
            std::ifstream input(path);
            if(!input)
            {
                return {};
            }

            std::string value;
            std::getline(input, value);
            while(!value.empty() && (value.back() == '\r' || value.back() == '\n' || value.back() == ' ' || value.back() == '\t'))
            {
                value.pop_back();
            }
            std::size_t first = 0;
            while(first < value.size() && (value[first] == ' ' || value[first] == '\t'))
            {
                ++first;
            }
            if(first != 0)
            {
                value.erase(0, first);
            }
            return value;
        }

        [[nodiscard]] std::filesystem::path sysfsPath(const std::filesystem::path &devicePath)
        {
            return std::filesystem::path("/sys/class/hidraw") / devicePath.filename() / "device";
        }

        [[nodiscard]] std::uint16_t readHexId(const std::filesystem::path &path) noexcept
        {
            try
            {
                const std::string text = readTextFile(path);
                if(text.empty())
                {
                    return 0;
                }

                unsigned int value = 0;
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
                return error == std::errc{} && end == text.data() + text.size() && value <= std::numeric_limits<std::uint16_t>::max()
                           ? static_cast<std::uint16_t>(value)
                           : 0;
            }
            catch(...)
            {
                return 0;
            }
        }

        class UniqueFileDescriptor final
        {
        public:
            explicit UniqueFileDescriptor(int value = -1) noexcept
                : value_(value)
            {
            }

            ~UniqueFileDescriptor()
            {
                reset();
            }

            UniqueFileDescriptor(const UniqueFileDescriptor &) = delete;
            UniqueFileDescriptor &operator=(const UniqueFileDescriptor &) = delete;

            UniqueFileDescriptor(UniqueFileDescriptor &&other) noexcept
                : value_(std::exchange(other.value_, -1))
            {
            }

            UniqueFileDescriptor &operator=(UniqueFileDescriptor &&other) noexcept
            {
                if(this != &other)
                {
                    reset(std::exchange(other.value_, -1));
                }
                return *this;
            }

            [[nodiscard]] int get() const noexcept
            {
                return value_;
            }

            [[nodiscard]] int release() noexcept
            {
                return std::exchange(value_, -1);
            }

            void reset(int value = -1) noexcept
            {
                if(value_ >= 0)
                {
                    ::close(value_);
                }
                value_ = value;
            }

        private:
            int value_ = -1;
        };

        void readSysfsIdentity(Types::DeviceInfo &info, const std::filesystem::path &base)
        {
            std::error_code error{};
            std::filesystem::path current = std::filesystem::weakly_canonical(base, error);
            if(error)
            {
                return;
            }

            for(unsigned int depth = 0; depth < 6 && !current.empty(); ++depth)
            {
                if(info.manufacturer.empty())
                {
                    info.manufacturer = readTextFile(current / "manufacturer");
                }
                if(info.name.empty())
                {
                    info.name = readTextFile(current / "product");
                }
                if(info.serialNumber.empty())
                {
                    info.serialNumber = readTextFile(current / "serial");
                }
                if(info.vendorId == 0)
                {
                    info.vendorId = readHexId(current / "idVendor");
                }
                if(info.productId == 0)
                {
                    info.productId = readHexId(current / "idProduct");
                }

                if(!info.manufacturer.empty() && !info.name.empty() && info.vendorId != 0 && info.productId != 0)
                {
                    break;
                }
                const std::filesystem::path parent = current.parent_path();
                if(parent == current)
                {
                    break;
                }
                current = parent;
            }
        }

        [[nodiscard]] bool readReportDescriptor(const std::filesystem::path &devicePath, Types::Descriptor &descriptor)
        {
            const std::filesystem::path path = sysfsPath(devicePath) / "report_descriptor";
            std::ifstream input(path, std::ios::binary);
            if(!input)
            {
                return false;
            }

            std::vector<char> raw{};
            std::array<char, 4096> chunk{};
            const std::size_t maximumBytes = Types::ParseLimits{}.maximumDescriptorBytes;
            while(input)
            {
                input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
                const std::streamsize count = input.gcount();
                if(count <= 0)
                {
                    break;
                }
                if(static_cast<std::size_t>(count) > maximumBytes - raw.size())
                {
                    return false;
                }
                raw.insert(raw.end(), chunk.begin(), chunk.begin() + count);
            }
            if(input.bad() || raw.empty())
            {
                return false;
            }

            std::vector<std::byte> bytes(raw.size());
            std::transform(
                raw.begin(),
                raw.end(),
                bytes.begin(),
                [](char value)
                {
                    return static_cast<std::byte>(static_cast<unsigned char>(value));
                });
            auto parsed = parseReportDescriptor(bytes);
            if(!parsed.ok())
            {
                return false;
            }
            descriptor = std::move(parsed.value());
            return true;
        }

        [[nodiscard]] Types::DeviceInfo queryDeviceInfo(const std::filesystem::path &path, int descriptor)
        {
            Types::DeviceInfo info{};
            info.path = path.string();
            info.accessible = descriptor >= 0;

            const std::filesystem::path sysfs = sysfsPath(path);
            readSysfsIdentity(info, sysfs);
            if(descriptor >= 0)
            {
                hidraw_devinfo nativeInfo{};
                if(ioctl(descriptor, HIDIOCGRAWINFO, &nativeInfo) == 0)
                {
                    info.bus = nativeInfo.bustype;
                    if(info.vendorId == 0)
                    {
                        info.vendorId = static_cast<std::uint16_t>(nativeInfo.vendor);
                    }
                    if(info.productId == 0)
                    {
                        info.productId = static_cast<std::uint16_t>(nativeInfo.product);
                    }
                }

                std::array<char, 256> name{};
                if(ioctl(descriptor, HIDIOCGRAWNAME(name.size()), name.data()) >= 0 && info.name.empty())
                {
                    name.back() = '\0';
                    info.name = name.data();
                }
            }
            return info;
        }

        /// ------------------------------------------------------------
        /// hidraw report transport
        /// ------------------------------------------------------------

        [[nodiscard]] Status reportStatus(std::size_t count, ssize_t written) noexcept
        {
            if(written < 0)
            {
                return nativeFailure(Code::WriteFailed, "Writing the HID Output report failed.");
            }
            if(static_cast<std::size_t>(written) != count)
            {
                return failure(Code::PartialWrite, "The HID Output report was only partially written.");
            }
            return {};
        }

        class LinuxConnection final : public NativeConnection
        {
        public:
            LinuxConnection(
                UniqueFileDescriptor descriptor,
                bool usesReportIds,
                std::size_t maximumInputBytes,
                std::size_t maximumOutputBytes,
                std::size_t maximumFeatureBytes)
                : descriptor_(std::move(descriptor))
                , usesReportIds_(usesReportIds)
                , inputBuffer_(maximumInputBytes)
                , outputBuffer_(maximumOutputBytes)
                , featureBuffer_(maximumFeatureBytes)
            {
            }

            ~LinuxConnection() override = default;

            [[nodiscard]] SizeResult readInput(std::span<std::byte> destination, std::chrono::milliseconds timeout) noexcept override
            {
                pollfd item{.fd = descriptor_.get(), .events = POLLIN, .revents = 0};
                const auto boundedTimeout = std::min<std::int64_t>(timeout.count(), std::numeric_limits<int>::max());
                const int ready = poll(&item, 1, static_cast<int>(boundedTimeout));

                if(ready == 0)
                {
                    return SizeResult::failure(failure(Code::TimedOut));
                }

                if(ready < 0)
                {
                    return SizeResult::failure(nativeFailure(Code::ReadFailed, "Waiting for a HID Input report failed."));
                }

                if((item.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
                {
                    return SizeResult::failure(failure(Code::NotFound, "The HID interface was disconnected."));
                }

                // Read and validate the native report.
                const ssize_t count = read(descriptor_.get(), inputBuffer_.data(), inputBuffer_.size());
                if(count < 0)
                {
                    return SizeResult::failure(nativeFailure(Code::ReadFailed, "Reading a HID Input report failed."));
                }

                if(count == 0)
                {
                    return SizeResult::failure(failure(Code::EndOfStream));
                }

                if(static_cast<std::size_t>(count) > destination.size())
                {
                    return SizeResult::failure(failure(Code::DestinationTooSmall));
                }

                std::copy_n(inputBuffer_.begin(), static_cast<std::size_t>(count), destination.begin());
                return SizeResult::success(static_cast<std::size_t>(count));
            }

            // Output reports
            [[nodiscard]] Status writeOutput(std::span<const std::byte> report) noexcept override
            {
                std::span<const std::byte> request = report;
                if(!usesReportIds_)
                {
                    if(report.size() + 1U > outputBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    outputBuffer_.front() = std::byte{0};
                    std::copy(report.begin(), report.end(), outputBuffer_.begin() + 1);
                    request = std::span<const std::byte>(outputBuffer_).first(report.size() + 1U);
                }

                return reportStatus(request.size(), write(descriptor_.get(), request.data(), request.size()));
            }

            // Feature reports
            [[nodiscard]] Status getFeature(std::span<std::byte> report) noexcept override
            {
                if(report.empty())
                {
                    return failure(Code::InvalidArgument);
                }

                std::span<std::byte> request = report;
                if(!usesReportIds_)
                {
                    if(report.size() + 1U > featureBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    featureBuffer_.front() = std::byte{0};
                    request = std::span<std::byte>(featureBuffer_.data(), report.size() + 1U);
                }
                else if(std::to_integer<std::uint8_t>(report.front()) == 0)
                {
                    return failure(Code::InvalidData, "A numbered Feature report requires a nonzero report ID.");
                }
                else
                {
                    if(report.size() > featureBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    std::copy(report.begin(), report.end(), featureBuffer_.begin());
                    request = std::span<std::byte>(featureBuffer_.data(), report.size());
                }
                if(request.size() > 16383U)
                {
                    return failure(Code::SizeLimitExceeded, "The Linux HID Feature-report ioctl size limit was exceeded.");
                }

                // Read the native report and remove the transport prefix.
                if(ioctl(descriptor_.get(), HIDIOCGFEATURE(request.size()), request.data()) < 0)
                {
                    return nativeFailure(Code::ReadFailed, "Reading a HID Feature report failed.");
                }
                const std::size_t prefixBytes = usesReportIds_ ? 0U : 1U;
                std::copy_n(featureBuffer_.begin() + static_cast<std::ptrdiff_t>(prefixBytes), report.size(), report.begin());
                return {};
            }

            [[nodiscard]] Status setFeature(std::span<const std::byte> report) noexcept override
            {
                if(report.empty())
                {
                    return failure(Code::InvalidArgument);
                }

                std::span<const std::byte> request = report;
                if(!usesReportIds_)
                {
                    if(report.size() + 1U > featureBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    featureBuffer_.front() = std::byte{0};
                    std::copy(report.begin(), report.end(), featureBuffer_.begin() + 1);
                    request = std::span<const std::byte>(featureBuffer_).first(report.size() + 1U);
                }
                else
                {
                    if(std::to_integer<std::uint8_t>(report.front()) == 0)
                    {
                        return failure(Code::InvalidData, "A numbered Feature report requires a nonzero report ID.");
                    }
                    if(report.size() > featureBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    std::copy(report.begin(), report.end(), featureBuffer_.begin());
                    request = std::span<const std::byte>(featureBuffer_).first(report.size());
                }
                if(request.size() > 16383U)
                {
                    return failure(Code::SizeLimitExceeded, "The Linux HID Feature-report ioctl size limit was exceeded.");
                }

                const ssize_t written = ioctl(descriptor_.get(), HIDIOCSFEATURE(request.size()), request.data());
                if(written < 0)
                {
                    return nativeFailure(Code::WriteFailed, "Writing a HID Feature report failed.");
                }
                if(static_cast<std::size_t>(written) != request.size())
                {
                    return failure(Code::PartialWrite, "The HID Feature report was only partially written.");
                }
                return {};
            }

        private:
            UniqueFileDescriptor descriptor_{};
            bool usesReportIds_ = false;
            std::vector<std::byte> inputBuffer_{};
            std::vector<std::byte> outputBuffer_{};
            std::vector<std::byte> featureBuffer_{};
        };

        /// ------------------------------------------------------------
        /// Report sizing
        /// ------------------------------------------------------------

        [[nodiscard]] std::size_t maximumTransportBytes(const Types::Descriptor &descriptor, Types::ReportType type) noexcept
        {
            std::size_t result = 0;
            for(const Types::ReportLayout &report : descriptor.reports)
            {
                if(report.type == type)
                {
                    // hidraw Output and Feature buffers always include a report-number byte.
                    const std::size_t prefix = type == Types::ReportType::Input ? (descriptor.usesReportIds ? 1U : 0U) : 1U;
                    if(report.byteLength() <= std::numeric_limits<std::size_t>::max() - prefix)
                    {
                        result = std::max(result, report.byteLength() + prefix);
                    }
                }
            }
            return result;
        }

        [[nodiscard]] bool hasReports(const Types::Descriptor &descriptor, Types::ReportType type) noexcept
        {
            return std::any_of(
                descriptor.reports.begin(),
                descriptor.reports.end(),
                [type](const Types::ReportLayout &report)
                {
                    return report.type == type;
                });
        }

    } // namespace

    /// ------------------------------------------------------------
    /// Device discovery
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>> enumerateDevices() noexcept
    {
        try
        {
            std::vector<Types::DeviceInfo> devices{};
            std::error_code error{};
            const std::filesystem::path deviceRoot{"/dev"};
            for(std::filesystem::directory_iterator entry(deviceRoot, error), end; entry != end; entry.increment(error))
            {
                if(error)
                {
                    return InfoResult::failure(failure(Code::DirectoryListFailed, "Listing Linux HID interfaces failed."));
                }
                const std::string name = entry->path().filename().string();
                if(!name.starts_with("hidraw"))
                {
                    continue;
                }

                const int descriptor = ::open(entry->path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
                const UniqueFileDescriptor handle(descriptor);
                Types::DeviceInfo info = queryDeviceInfo(entry->path(), handle.get());
                devices.push_back(std::move(info));
            }
            if(error)
            {
                return InfoResult::failure(failure(Code::DirectoryListFailed, "Listing Linux HID interfaces failed."));
            }
            return InfoResult::success(std::move(devices));
        }
        catch(const std::bad_alloc &)
        {
            return InfoResult::failure(failure(Code::OutOfMemory));
        }
        catch(...)
        {
            return InfoResult::failure(failure(Code::Unknown, "Linux HID interfaces could not be enumerated."));
        }
    }

    /// ------------------------------------------------------------
    /// Device opening
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<OpenedDevice> openDevice(std::string_view path, std::size_t maximumFeatureReportBytes) noexcept
    {
        try
        {
            const std::string deviceName(path);
            UniqueFileDescriptor descriptor(::open(deviceName.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC));
            if(descriptor.get() < 0)
            {
                return OpenResult::failure(nativeFailure(Code::OpenFailed, "Opening the Linux HID interface failed."));
            }

            const std::filesystem::path devicePath{deviceName};
            Types::DeviceInfo info = queryDeviceInfo(devicePath, descriptor.get());
            hidraw_devinfo nativeInfo{};
            if(ioctl(descriptor.get(), HIDIOCGRAWINFO, &nativeInfo) < 0)
            {
                return OpenResult::failure(failure(Code::InvalidArgument, "The path is not a Linux hidraw interface."));
            }

            Types::Descriptor reportDescriptor{};
            if(!readReportDescriptor(devicePath, reportDescriptor) || reportDescriptor.reports.empty())
            {
                return OpenResult::failure(failure(Code::InvalidData, "The HID interface has no report descriptor."));
            }
            const std::size_t maximumInputReportBytes = maximumTransportBytes(reportDescriptor, Types::ReportType::Input);
            if(hasReports(reportDescriptor, Types::ReportType::Input) && maximumInputReportBytes == 0)
            {
                return OpenResult::failure(failure(Code::InvalidData, "The HID Input report size is invalid."));
            }
            if(!reportDescriptor.collections.empty())
            {
                info.usagePage = reportDescriptor.collections.front().usage.page;
                info.usage = reportDescriptor.collections.front().usage.id;
            }

            OpenedDevice opened{};
            opened.connection = std::make_unique<LinuxConnection>(
                std::move(descriptor),
                reportDescriptor.usesReportIds,
                maximumInputReportBytes,
                reportDescriptor.usesReportIds ? 0 : maximumTransportBytes(reportDescriptor, Types::ReportType::Output),
                std::min({
                    maximumTransportBytes(reportDescriptor, Types::ReportType::Feature),
                    maximumFeatureReportBytes + 1U,
                    std::size_t{16383U},
                }));
            opened.info = std::move(info);
            opened.descriptor = std::move(reportDescriptor);
            return OpenResult::success(std::move(opened));
        }
        catch(const std::bad_alloc &)
        {
            return OpenResult::failure(failure(Code::OutOfMemory));
        }
        catch(...)
        {
            return OpenResult::failure(failure(Code::Unknown, "The Linux HID interface could not be opened."));
        }
    }
} // namespace GameWIP::HID::Platform
