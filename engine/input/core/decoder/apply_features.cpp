/// @file apply_features.cpp
/// @brief Queues and polls opted-in HID Feature reports.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"

#include "hid/descriptor.h"

#include <algorithm>
#include <iterator>
#include <new>
#include <utility>

namespace GameWIP::Input
{
    /// ------------------------------------------------------------
    /// Feature request helpers
    /// ------------------------------------------------------------

    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(Status(code));
        }

        [[nodiscard]] Internal::DecoderSourceRecord *findSource(std::vector<Internal::DecoderSourceRecord> &sources, BackendSourceRef id) noexcept
        {
            const auto source = std::find_if(
                sources.begin(),
                sources.end(),
                [id](const Internal::DecoderSourceRecord &candidate)
                {
                    return candidate.id == id && candidate.reported;
                });
            return source == sources.end() ? nullptr : &*source;
        }

        [[nodiscard]] std::size_t featureReportByteCount(const GameWIP::HID::Types::Descriptor &descriptor, std::uint8_t reportId) noexcept
        {
            const GameWIP::HID::Types::ReportLayout *layout =
                GameWIP::HID::findReport(descriptor, GameWIP::HID::Types::ReportType::Feature, reportId);
            if(layout == nullptr)
            {
                return 0;
            }

            return layout->byteLength() + (descriptor.usesReportIds ? 1U : 0U);
        }

        [[nodiscard]] std::size_t featureReportBufferSize(const GameWIP::HID::Types::Descriptor &descriptor, std::size_t maximumBytes) noexcept
        {
            std::size_t bufferSize = 0;
            for(const GameWIP::HID::Types::ReportLayout &report : descriptor.reports)
            {
                if(report.type != GameWIP::HID::Types::ReportType::Feature)
                {
                    continue;
                }

                const std::size_t reportBytes = report.byteLength() + (descriptor.usesReportIds ? 1U : 0U);
                if(reportBytes <= maximumBytes)
                {
                    bufferSize = std::max(bufferSize, reportBytes);
                }
            }
            return bufferSize;
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Feature request application
    /// ------------------------------------------------------------

    OperationResult Internal::DecoderManager::applyFeatureRequests(SystemState &)
    {
        for(const DecoderProposalBatch &batch : proposalBatches_)
        {
            const auto entryIterator = std::find_if(
                entries_.begin(),
                entries_.end(),
                [&batch](const Entry &candidate)
                {
                    return candidate.id == batch.decoderId;
                });
            if(entryIterator == entries_.end() || !entryIterator->enabled || !entryIterator->options.featureReports)
            {
                continue;
            }

            Entry &entry = *entryIterator;
            for(const DecoderProposal &proposal : batch.proposals)
            {
                if(proposal.kind != DecoderProposal::Kind::RequestFeatureReport)
                {
                    continue;
                }

                const auto completeFailure = [&entry, &proposal](Status status)
                {
                    entry.completedFeatureReports.push_back({
                        .source = proposal.source,
                        .requestId = proposal.requestId,
                        .status = std::move(status),
                    });
                };

                try
                {
                    // Resolve the live HID source before opening its transport.
                    DecoderSourceRecord *source = findSource(sources_, proposal.source);
                    if(source == nullptr || !source->descriptor.connected)
                    {
                        completeFailure(Status(StatusCode::NotFound));
                        continue;
                    }

                    if(source->transportLocator.empty())
                    {
                        completeFailure(Status(StatusCode::Unsupported));
                        continue;
                    }

                    auto transport = std::find_if(
                        entry.featureTransports.begin(),
                        entry.featureTransports.end(),
                        [&proposal](const Entry::FeatureTransport &candidate)
                        {
                            return candidate.source == proposal.source;
                        });
                    if(transport != entry.featureTransports.end() && !transport->connection.isOpen())
                    {
                        entry.featureTransports.erase(transport);
                        transport = entry.featureTransports.end();
                    }

                    if(transport == entry.featureTransports.end())
                    {
                        // Reuse an idle transport slot when the configured bound is reached.
                        if(entry.featureTransports.size() >= entry.options.maximumPendingFeatureRequests)
                        {
                            const auto idle = std::find_if(
                                entry.featureTransports.begin(),
                                entry.featureTransports.end(),
                                [&entry](const Entry::FeatureTransport &candidate)
                                {
                                    return std::none_of(
                                        entry.pendingFeatureRequests.begin(),
                                        entry.pendingFeatureRequests.end(),
                                        [&candidate](const Entry::PendingFeatureRequest &request)
                                        {
                                            return request.source == candidate.source;
                                        });
                                });
                            if(idle == entry.featureTransports.end())
                            {
                                completeFailure(Status(StatusCode::ResourceBusy));
                                continue;
                            }
                            entry.featureTransports.erase(idle);
                        }

                        Entry::FeatureTransport nextTransport{};
                        nextTransport.source = proposal.source;
                        nextTransport.transportLocator = source->transportLocator;

                        GameWIP::HID::Types::DeviceInfo device{};
                        device.path = source->transportLocator;
                        device.name = source->descriptor.name;
                        device.manufacturer = source->descriptor.manufacturer;
                        device.accessible = true;
                        if(source->descriptor.vendorId.has_value())
                        {
                            device.vendorId = *source->descriptor.vendorId;
                        }
                        if(source->descriptor.productId.has_value())
                        {
                            device.productId = *source->descriptor.productId;
                        }

                        const GameWIP::HID::Types::DeviceConfiguration configuration{
                            .maximumPendingFeatureRequests = entry.options.maximumPendingFeatureRequests,
                            .maximumFeatureReportBytes = entry.options.maximumFeatureReportBytes,
                        };
                        const auto openResult = nextTransport.connection.open(device, configuration);
                        if(!openResult.ok())
                        {
                            completeFailure(openResult.status());
                            continue;
                        }

                        const GameWIP::HID::Types::Descriptor *descriptor = nextTransport.connection.descriptor();
                        if(descriptor == nullptr)
                        {
                            completeFailure(Status(StatusCode::NotOpen));
                            continue;
                        }
                        nextTransport.scratch.resize(featureReportBufferSize(*descriptor, entry.options.maximumFeatureReportBytes));

                        entry.featureTransports.push_back(std::move(nextTransport));
                        transport = std::prev(entry.featureTransports.end());
                    }

                    // Queue the native request and reserve its bounded completion buffer.
                    const GameWIP::HID::Types::Descriptor *descriptor = transport->connection.descriptor();
                    if(descriptor == nullptr)
                    {
                        completeFailure(Status(StatusCode::NotOpen));
                        continue;
                    }
                    const std::size_t reportBytes = featureReportByteCount(*descriptor, proposal.reportId);
                    if(reportBytes == 0)
                    {
                        completeFailure(Status(StatusCode::NotFound));
                        continue;
                    }
                    if(reportBytes > entry.options.maximumFeatureReportBytes)
                    {
                        completeFailure(Status(StatusCode::SizeLimitExceeded));
                        continue;
                    }

                    Entry::PendingFeatureRequest pending{};
                    pending.source = proposal.source;
                    pending.requestId = proposal.requestId;
                    pending.bytes.resize(reportBytes);

                    const auto requestResult = transport->connection.requestFeatureReport(proposal.reportId);
                    if(!requestResult.ok())
                    {
                        completeFailure(requestResult.status());
                        continue;
                    }

                    pending.transportRequestId = requestResult.value();
                    entry.pendingFeatureRequests.push_back(std::move(pending));
                }
                catch(const std::bad_alloc &)
                {
                    completeFailure(Status(StatusCode::OutOfMemory));
                }
            }
        }
        return OperationResult::success();
    }

    /// ------------------------------------------------------------
    /// Feature completion polling
    /// ------------------------------------------------------------

    OperationResult Internal::DecoderManager::pollFeatureReports() noexcept
    {
        try
        {
            for(Entry &entry : entries_)
            {
                if(!entry.enabled || !entry.options.featureReports)
                {
                    continue;
                }

                // Drain completed reports from each open transport.
                for(Entry::FeatureTransport &transport : entry.featureTransports)
                {
                    while(transport.connection.isOpen())
                    {
                        auto pollResult = transport.connection.pollFeatureReport(transport.scratch);
                        if(!pollResult.ok())
                        {
                            if(pollResult.status().code() == StatusCode::WouldBlock)
                            {
                                break;
                            }

                            for(auto request = entry.pendingFeatureRequests.begin(); request != entry.pendingFeatureRequests.end();)
                            {
                                if(request->source != transport.source)
                                {
                                    ++request;
                                    continue;
                                }

                                entry.completedFeatureReports.push_back({
                                    .source = request->source,
                                    .requestId = request->requestId,
                                    .status = pollResult.status(),
                                });
                                request = entry.pendingFeatureRequests.erase(request);
                            }
                            transport.connection.close();
                            break;
                        }

                        const GameWIP::HID::Types::FeatureReportCompletion &completion = pollResult.value();
                        auto request = std::find_if(
                            entry.pendingFeatureRequests.begin(),
                            entry.pendingFeatureRequests.end(),
                            [&transport, &completion](const Entry::PendingFeatureRequest &candidate)
                            {
                                return candidate.source == transport.source && candidate.transportRequestId == completion.requestId;
                            });
                        if(request == entry.pendingFeatureRequests.end())
                        {
                            continue;
                        }

                        Entry::CompletedFeatureReport completed{};
                        completed.source = request->source;
                        completed.requestId = request->requestId;
                        completed.status = completion.operationStatus;
                        if(completion.operationStatus.ok())
                        {
                            if(completion.bytesWritten > request->bytes.size())
                            {
                                completed.status = Status(StatusCode::InvalidData);
                            }
                            else
                            {
                                std::copy_n(transport.scratch.begin(), completion.bytesWritten, request->bytes.begin());
                                request->bytes.resize(completion.bytesWritten);
                                completed.bytes = std::move(request->bytes);
                            }
                        }

                        entry.completedFeatureReports.push_back(std::move(completed));
                        entry.pendingFeatureRequests.erase(request);
                    }
                }
            }
            return OperationResult::success();
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }
    }

    /// ------------------------------------------------------------
    /// Stale transport cleanup
    /// ------------------------------------------------------------

    void Internal::DecoderManager::retireFeatureTransports() noexcept
    {
        for(Entry &entry : entries_)
        {
            for(auto transport = entry.featureTransports.begin(); transport != entry.featureTransports.end();)
            {
                const auto source = std::find_if(
                    sources_.begin(),
                    sources_.end(),
                    [transport](const DecoderSourceRecord &candidate)
                    {
                        return candidate.id == transport->source && candidate.reported;
                    });
                const bool sourceUnavailable = source == sources_.end() || !source->descriptor.connected;
                const bool locatorChanged = !sourceUnavailable && source->transportLocator != transport->transportLocator;
                if(!sourceUnavailable && !locatorChanged)
                {
                    ++transport;
                    continue;
                }

                transport->connection.close();
                for(auto request = entry.pendingFeatureRequests.begin(); request != entry.pendingFeatureRequests.end();)
                {
                    if(request->source != transport->source)
                    {
                        ++request;
                        continue;
                    }

                    entry.completedFeatureReports.push_back({
                        .source = request->source,
                        .requestId = request->requestId,
                        .status = Status(sourceUnavailable ? StatusCode::NotFound : StatusCode::Interrupted),
                    });
                    request = entry.pendingFeatureRequests.erase(request);
                }
                transport = entry.featureTransports.erase(transport);
            }
        }
    }
} // namespace GameWIP::Input
