/// @file connection.cpp
/// @brief Owns the cross-platform HID connection and request queue.

#include "hid/device.h"

#include "base/thread_name.h"
#include "hid/descriptor.h"
#include "hid/device/internal/device_connection_state.h"
#include "hid/device/platform/backend.h"
#include "hid/report.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <new>
#include <string_view>
#include <utility>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Feature-report worker
    /// ------------------------------------------------------------

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using VoidResult = GameWIP::Status::Types::Result<void>;
        using SizeResult = GameWIP::Status::Types::Result<std::size_t>;
        using RequestResult = GameWIP::Status::Types::Result<std::uint64_t>;
        using CompletionResult = GameWIP::Status::Types::Result<Types::FeatureReportCompletion>;

        [[nodiscard]] Status failure(Code code, std::string_view message = {}) noexcept
        {
            return Status::withDiagnostic(code, message);
        }

        void runFeatureRequests(Internal::DeviceConnectionState &state, const std::stop_token &stop) noexcept
        {
            GameWIP::Base::setCurrentThreadName("HID Features");

            while(!stop.stop_requested())
            {
                Internal::FeatureReportRequest request{};

                // Wait for and remove the next request.
                {
                    std::unique_lock lock(state.mutex);
                    if(!state.condition.wait(
                           lock,
                           stop,
                           [&state]
                           {
                               return !state.requests.empty();
                           }))
                    {
                        break;
                    }

                    request = std::move(state.requests.front());
                    state.requests.erase(state.requests.begin());
                }

                // Perform transport I/O without holding the queue lock.
                Status operationStatus{};
                {
                    std::lock_guard ioLock(state.ioMutex);
                    if(state.native == nullptr)
                    {
                        operationStatus = failure(Code::NotOpen);
                    }
                    else if(request.write)
                    {
                        operationStatus = state.native->setFeature(request.bytes);
                    }
                    else
                    {
                        operationStatus = state.native->getFeature(request.bytes);
                    }
                }

                // Publish the completion unless shutdown has begun.
                std::lock_guard lock(state.mutex);
                if(!stop.stop_requested())
                {
                    state.completions.push_back({
                        .id = request.id,
                        .status = std::move(operationStatus),
                        .bytes = std::move(request.bytes),
                        .write = request.write,
                    });
                }
            }
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Connection lifecycle
    /// ------------------------------------------------------------

    Internal::DeviceConnectionState::~DeviceConnectionState()
    {
        worker.request_stop();
        condition.notify_all();
    }

    DeviceConnection::DeviceConnection() noexcept = default;

    DeviceConnection::~DeviceConnection()
    {
        close();
    }

    DeviceConnection::DeviceConnection(DeviceConnection &&) noexcept = default;

    DeviceConnection &DeviceConnection::operator=(DeviceConnection &&) noexcept = default;

    GameWIP::Status::Types::Result<void> DeviceConnection::open(const Types::DeviceInfo &device, Types::DeviceConfiguration configuration) noexcept
    {
        // Validate the connection state and requested limits.
        if(state_ != nullptr && state_->opened)
        {
            return VoidResult::failure(failure(Code::AlreadyOpen));
        }

        if(device.path.empty() || device.path.contains('\0') || configuration.maximumPendingFeatureRequests == 0 ||
           configuration.maximumPendingFeatureRequests > 256 || configuration.maximumFeatureReportBytes == 0 ||
           configuration.maximumFeatureReportBytes > 65536)
        {
            return VoidResult::failure(failure(Code::InvalidArgument, "The device path or Feature-report limits are invalid."));
        }

        // Open the native interface and prepare reusable connection state.
        try
        {
            auto opened = Platform::openDevice(device.path, configuration.maximumFeatureReportBytes);
            if(!opened.ok())
            {
                return VoidResult::failure(opened.status());
            }

            auto state = std::make_unique<Internal::DeviceConnectionState>();
            state->configuration = configuration;
            state->info = std::move(opened.value().info);
            state->descriptor = std::move(opened.value().descriptor);
            state->hasInputReports = std::any_of(
                state->descriptor.reports.begin(),
                state->descriptor.reports.end(),
                [](const Types::ReportLayout &report)
                {
                    return report.type == Types::ReportType::Input;
                });
            state->native = std::move(opened.value().connection);
            state->opened = true;
            state_ = std::move(state);
            return VoidResult::success();
        }
        catch(const std::bad_alloc &)
        {
            return VoidResult::failure(failure(Code::OutOfMemory));
        }
        catch(...)
        {
            return VoidResult::failure(failure(Code::Unknown, "The HID interface could not be opened."));
        }
    }

    void DeviceConnection::close() noexcept
    {
        if(state_ == nullptr)
        {
            return;
        }

        state_->opened = false;
        state_->worker.request_stop();
        state_->condition.notify_all();
        if(state_->worker.joinable())
        {
            state_->worker.join();
        }

        {
            std::lock_guard ioLock(state_->ioMutex);
            state_->native.reset();
        }
        state_->requests.clear();
        state_->completions.clear();
        state_->outstandingRequests = 0;
        state_.reset();
    }

    bool DeviceConnection::isOpen() const noexcept
    {
        return state_ != nullptr && state_->opened;
    }

    const Types::DeviceInfo *DeviceConnection::info() const noexcept
    {
        return isOpen() ? &state_->info : nullptr;
    }

    const Types::Descriptor *DeviceConnection::descriptor() const noexcept
    {
        return isOpen() ? &state_->descriptor : nullptr;
    }

    /// ------------------------------------------------------------
    /// Input and Output reports
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::size_t> DeviceConnection::readInput(
        std::span<std::byte> destination,
        std::chrono::milliseconds timeout) noexcept
    {
        // Validate the connection and destination.
        if(!isOpen())
        {
            return SizeResult::failure(failure(Code::NotOpen));
        }

        if(destination.empty() || timeout.count() < 0)
        {
            return SizeResult::failure(failure(Code::InvalidArgument));
        }

        if(!state_->hasInputReports)
        {
            return SizeResult::failure(failure(Code::Unsupported, "The HID interface does not define Input reports."));
        }

        const auto boundedTimeout = std::min(timeout, std::chrono::milliseconds{std::numeric_limits<std::int32_t>::max()});
        const auto readDeadline = std::chrono::steady_clock::now() + boundedTimeout;
        std::unique_lock<std::timed_mutex> ioLock(state_->ioMutex, std::defer_lock);
        const bool acquired = boundedTimeout == std::chrono::milliseconds::zero() ? ioLock.try_lock() : ioLock.try_lock_until(readDeadline);
        if(!acquired)
        {
            return SizeResult::failure(failure(boundedTimeout == std::chrono::milliseconds::zero() ? Code::ResourceBusy : Code::TimedOut));
        }

        const auto remaining = readDeadline - std::chrono::steady_clock::now();
        const auto remainingMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(remaining);
        SizeResult result = state_->native->readInput(destination, std::max(remainingMilliseconds, std::chrono::milliseconds::zero()));
        if(!result.ok())
        {
            if(boundedTimeout == std::chrono::milliseconds::zero() && result.status().code() == Code::TimedOut)
            {
                return SizeResult::failure(failure(Code::WouldBlock));
            }
            return result;
        }

        // Validate the returned payload against its descriptor layout.
        const std::size_t byteCount = result.value();
        const std::size_t prefixBytes = state_->descriptor.usesReportIds ? 1U : 0U;
        if(byteCount > destination.size() || byteCount < prefixBytes)
        {
            return SizeResult::failure(failure(Code::InvalidData, "The device returned an invalid Input report length."));
        }
        const std::uint8_t reportId = prefixBytes == 0 ? 0 : std::to_integer<std::uint8_t>(destination.front());
        const Types::ReportLayout *layout = findReport(state_->descriptor, Types::ReportType::Input, reportId);
        if(layout == nullptr || (layout->bitLengthKnown ? byteCount != layout->byteLength() + prefixBytes
                                                        : byteCount <= prefixBytes || byteCount > layout->byteLength() + prefixBytes))
        {
            return SizeResult::failure(failure(Code::InvalidData, "The device returned an Input report outside its descriptor."));
        }
        return result;
    }

    GameWIP::Status::Types::Result<std::size_t> DeviceConnection::decodeInputReport(
        std::span<const std::byte> reportBytes,
        std::span<Types::DecodedInputValue> destination) const noexcept
    {
        if(!isOpen())
        {
            return SizeResult::failure(failure(Code::NotOpen));
        }

        if(state_->descriptor.source == Types::DescriptorSource::ReportDescriptor)
        {
            return GameWIP::HID::decodeInputReport(state_->descriptor, reportBytes, destination);
        }

        const auto view = reportView(state_->descriptor, Types::ReportType::Input, reportBytes);
        if(!view.ok())
        {
            return SizeResult::failure(view.status());
        }

        return state_->native->decodeInputReport(state_->descriptor, reportBytes, destination);
    }

    GameWIP::Status::Types::Result<void> DeviceConnection::writeOutput(std::span<const std::byte> report) noexcept
    {
        // Validate the connection and report buffer.
        if(!isOpen())
        {
            return failure(Code::NotOpen);
        }

        if(report.empty())
        {
            return failure(Code::InvalidArgument, "An Output report cannot be empty.");
        }

        const std::size_t prefixBytes = state_->descriptor.usesReportIds ? 1U : 0U;

        // Match the report to the descriptor before writing it.
        if(report.size() < prefixBytes)
        {
            return failure(Code::InvalidData, "The Output report is missing its report ID.");
        }
        const std::uint8_t reportId = prefixBytes == 0 ? 0 : std::to_integer<std::uint8_t>(report.front());
        const Types::ReportLayout *layout = findReport(state_->descriptor, Types::ReportType::Output, reportId);
        if(layout == nullptr || (layout->bitLengthKnown ? report.size() != layout->byteLength() + prefixBytes
                                                        : report.size() <= prefixBytes || report.size() > layout->byteLength() + prefixBytes))
        {
            return failure(Code::InvalidData, "The Output report does not match the device descriptor.");
        }

        std::lock_guard ioLock(state_->ioMutex);
        return state_->native->writeOutput(report);
    }

    /// ------------------------------------------------------------
    /// Feature-report requests
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::uint64_t> DeviceConnection::requestFeatureReport(std::uint8_t reportId) noexcept
    {
        if(!isOpen())
        {
            return RequestResult::failure(failure(Code::NotOpen));
        }

        const Types::ReportLayout *layout = findReport(state_->descriptor, Types::ReportType::Feature, reportId);
        if(layout == nullptr)
        {
            return RequestResult::failure(failure(Code::NotFound, "The Feature report ID is not present in the device descriptor."));
        }

        const std::size_t reportBytes = layout->byteLength() + (state_->descriptor.usesReportIds ? 1U : 0U);
        if(reportBytes == 0 || reportBytes > state_->configuration.maximumFeatureReportBytes)
        {
            return RequestResult::failure(failure(Code::SizeLimitExceeded, "The Feature report exceeds the configured request limit."));
        }

        // Queue the request and start the worker on first use.
        try
        {
            std::lock_guard lock(state_->mutex);
            if(state_->outstandingRequests >= state_->configuration.maximumPendingFeatureRequests)
            {
                return RequestResult::failure(failure(Code::ResourceBusy, "The bounded Feature-report queue is full."));
            }

            if(state_->nextRequestId == 0)
            {
                return RequestResult::failure(failure(Code::SizeLimitExceeded, "Feature-report request IDs are exhausted."));
            }

            state_->requests.reserve(state_->configuration.maximumPendingFeatureRequests);
            state_->completions.reserve(state_->configuration.maximumPendingFeatureRequests);

            Internal::FeatureReportRequest request{};
            request.id = state_->nextRequestId++;
            const std::uint64_t requestId = request.id;
            request.bytes.resize(reportBytes);
            request.write = false;
            if(state_->descriptor.usesReportIds)
            {
                request.bytes.front() = static_cast<std::byte>(reportId);
            }
            state_->requests.push_back(std::move(request));
            ++state_->outstandingRequests;

            if(!state_->worker.joinable())
            {
                try
                {
                    state_->worker = std::jthread(
                        [state = state_.get()](const std::stop_token &stop)
                        {
                            runFeatureRequests(*state, stop);
                        });
                }
                catch(...)
                {
                    state_->requests.pop_back();
                    --state_->outstandingRequests;
                    throw;
                }
            }
            state_->condition.notify_one();
            return RequestResult::success(requestId);
        }
        catch(const std::bad_alloc &)
        {
            return RequestResult::failure(failure(Code::OutOfMemory));
        }
        catch(...)
        {
            return RequestResult::failure(failure(Code::Unknown, "The Feature-report request could not be queued."));
        }
    }

    GameWIP::Status::Types::Result<std::uint64_t> DeviceConnection::requestFeatureReportWrite(std::span<const std::byte> report) noexcept
    {
        if(!isOpen())
        {
            return RequestResult::failure(failure(Code::NotOpen));
        }

        if(report.empty())
        {
            return RequestResult::failure(failure(Code::InvalidArgument, "A Feature report cannot be empty."));
        }
        const auto view = reportView(state_->descriptor, Types::ReportType::Feature, report);
        if(!view.ok())
        {
            return RequestResult::failure(view.status());
        }
        if(report.size() > state_->configuration.maximumFeatureReportBytes)
        {
            return RequestResult::failure(failure(Code::SizeLimitExceeded, "The Feature report exceeds the configured request limit."));
        }

        try
        {
            std::lock_guard lock(state_->mutex);
            if(state_->outstandingRequests >= state_->configuration.maximumPendingFeatureRequests)
            {
                return RequestResult::failure(failure(Code::ResourceBusy, "The bounded Feature-report queue is full."));
            }
            if(state_->nextRequestId == 0)
            {
                return RequestResult::failure(failure(Code::SizeLimitExceeded, "Feature-report request IDs are exhausted."));
            }

            state_->requests.reserve(state_->configuration.maximumPendingFeatureRequests);
            state_->completions.reserve(state_->configuration.maximumPendingFeatureRequests);
            Internal::FeatureReportRequest request{
                .id = state_->nextRequestId++,
                .bytes = std::vector<std::byte>{report.begin(), report.end()},
                .write = true,
            };
            const std::uint64_t requestId = request.id;
            state_->requests.push_back(std::move(request));
            ++state_->outstandingRequests;

            if(!state_->worker.joinable())
            {
                try
                {
                    state_->worker = std::jthread(
                        [state = state_.get()](const std::stop_token &stop)
                        {
                            runFeatureRequests(*state, stop);
                        });
                }
                catch(...)
                {
                    state_->requests.pop_back();
                    --state_->outstandingRequests;
                    throw;
                }
            }
            state_->condition.notify_one();
            return RequestResult::success(requestId);
        }
        catch(const std::bad_alloc &)
        {
            return RequestResult::failure(failure(Code::OutOfMemory));
        }
        catch(...)
        {
            return RequestResult::failure(failure(Code::Unknown, "The Feature-report write could not be queued."));
        }
    }

    GameWIP::Status::Types::Result<Types::FeatureReportCompletion> DeviceConnection::pollFeatureReport(std::span<std::byte> destination) noexcept
    {
        if(!isOpen())
        {
            return CompletionResult::failure(failure(Code::NotOpen));
        }

        std::lock_guard lock(state_->mutex);
        if(state_->completions.empty())
        {
            return CompletionResult::failure(failure(Code::WouldBlock));
        }

        // Copy the completed bytes before releasing the queue entry.
        const Internal::FeatureReportResult &result = state_->completions.front();
        if(result.status.ok() && !result.write && destination.size() < result.bytes.size())
        {
            return CompletionResult::failure(failure(Code::DestinationTooSmall));
        }

        if(result.status.ok() && !result.write && !result.bytes.empty())
        {
            std::copy(result.bytes.begin(), result.bytes.end(), destination.begin());
        }

        Types::FeatureReportCompletion completion{
            .requestId = result.id,
            .operationStatus = result.status,
            .bytesWritten = result.status.ok() ? result.bytes.size() : 0,
        };
        state_->completions.erase(state_->completions.begin());
        --state_->outstandingRequests;
        return CompletionResult::success(std::move(completion));
    }

} // namespace GameWIP::HID
