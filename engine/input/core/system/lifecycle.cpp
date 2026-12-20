/// @file lifecycle.cpp
/// @brief Opens, closes, and owns Input capture sessions.

#include "input/internal/system_state.h"
#include "input/internal/results.h"
#include "input/internal/provider_registry.h"
#include "input/internal/helpers/system_operation.h"
#include "input/decoder.h"

#include <atomic>
#include <cstddef>
#include <new>
#include <stdexcept>
#include <thread>
#include <utility>

namespace GameWIP::Input
{
    namespace
    {
        std::atomic<std::uint64_t> nextSystemInstance{1};
        using StatusCode = GameWIP::Status::Types::Code;
        using OperationStatus = GameWIP::Status::Types::Status;
        namespace SystemHelpers = Internal::Helpers;

        template <typename T> void releaseStorage(std::vector<T> &values) noexcept
        {
            std::vector<T>{}.swap(values);
        }
    } // namespace

    /// ------------------------------------------------------------
    /// System lifecycle
    /// ------------------------------------------------------------

    System::System() noexcept
        : impl_(std::unique_ptr<Internal::SystemState>(new (std::nothrow) Internal::SystemState{}))
    {
    }

    System::~System() noexcept
    {
        if(impl_ != nullptr)
        {
            const auto closeResult = close();
            if(!closeResult.ok())
            {
                // Keep callback contexts alive if native provider shutdown cannot be confirmed.
                [[maybe_unused]] auto *const abandoned = impl_.release();
            }
        }
    }

    GameWIP::Status::Types::Result<void> System::open(const Types::Configuration &configuration) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        if(impl_->open)
        {
            return Internal::result(
                impl_->ownerThread == std::this_thread::get_id() ? SystemHelpers::makeStatus(StatusCode::AlreadyOpen)
                                                                 : SystemHelpers::makeStatus(StatusCode::ResourceBusy));
        }

        // Validate queue capacities before allocating session state.
        impl_->captureRawReportsRequested = configuration.captureRawReports;
        impl_->captureParsedHidFields = impl_->decoders != nullptr && impl_->decoders->requestsParsedHidFields();
        const bool captureRawReports = impl_->captureRawReportsRequested || (impl_->decoders != nullptr && impl_->decoders->requestsRawReports());
        if(configuration.eventCapacity == 0 || configuration.maximumPendingTextBytes == 0 ||
           (captureRawReports && (configuration.rawReportCapacity == 0 || configuration.maximumRawReportBytes == 0)) ||
           (impl_->captureParsedHidFields && configuration.maximumRawReportFields == 0))
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::InvalidArgument));
        }

        try
        {
            // Establish configuration, ownership, and instance identity.
            impl_->sessionLifetime = std::make_shared<std::byte>();
            impl_->configuration = configuration;
            impl_->configuration.captureRawReports = false;
            impl_->ownerThread = std::this_thread::get_id();
            impl_->instance = nextSystemInstance.fetch_add(1, std::memory_order_relaxed);

            if(impl_->instance == 0)
            {
                impl_->instance = nextSystemInstance.fetch_add(1, std::memory_order_relaxed);
            }

            // Reset descriptor, event, and provider state.
            impl_->nextDeviceSlot = 1;
            impl_->nextElementSlot = 1;
            impl_->nextSequence = 1;
            impl_->deviceRevision = 0;
            impl_->textEnabled = configuration.enableText;
            impl_->providers.clear();
            impl_->backendPriorities.clear();
            impl_->nextBackendRegistrationOrder = 1;
            impl_->providerDispatchActive = false;
            impl_->closing = false;
            impl_->nextProviderToken = 1;
            impl_->backendStatuses.clear();
            impl_->devices.clear();
            impl_->states.clear();
            impl_->elementSuppressionCounts.clear();
            impl_->suppressedElementCount = 0;
            impl_->exposedDevices.clear();
            impl_->exposedDevicesValid = false;
            impl_->exposedDevicesRevision = 0;
            impl_->deviceAliases.clear();
            impl_->elementAliases.clear();
            impl_->elementSourceBindings.clear();
            impl_->deviceIdentityAliases.clear();
            impl_->invalidReportFailures.clear();
            impl_->backendFailureDetails.clear();
            impl_->pendingEvents.clear();
            impl_->pendingCoalescedValueEvents.clear();
            impl_->coalescedValueEventByElementSlot.clear();
            impl_->pendingDecoderEvents.clear();
            impl_->pendingControlObservations.clear();
            impl_->pendingControlEvents.clear();
            impl_->pendingValueEvents.clear();
            impl_->logicalControlGroups.clear();
            impl_->logicalControlGroupsRevision = 0;
            impl_->logicalControlGroupsDirty = true;
            impl_->logicalValueGroups.clear();
            impl_->logicalValueCandidates.clear();
            impl_->logicalValueGroupByElementSlot.clear();
            impl_->logicalValueGroupsRevision = 0;
            impl_->logicalValueGroupsDirty = true;
            impl_->pendingControlAggregationIncomplete = false;
            impl_->pendingRawReports.clear();
            impl_->pendingHidFields.clear();
            impl_->pendingRawReportFieldRanges.clear();
            impl_->captureParsedHidFields = false;
            impl_->decoderProcessedSequence = 0;
            impl_->decoderRawReportCursor = 0;
            impl_->pendingTextUtf8.clear();
            impl_->pendingDecoderFailure = {};
            impl_->captureDecoderSourceObservations = false;

            // Reserve configured queue capacities before opening the session.
            impl_->pendingEvents.reserve(configuration.eventCapacity);

            if(configuration.enableText)
            {
                impl_->pendingTextUtf8.reserve(configuration.maximumPendingTextBytes);
            }

            // Publish the initialized session.
            impl_->pendingDroppedEvents = 0;
            impl_->pendingDroppedObservations = 0;
            impl_->pendingDiscontinuity = false;
            impl_->health = {};

            // Start registered decoders after session storage is ready.
            if(impl_->decoders != nullptr)
            {
                const auto decoderResult = impl_->decoders->start();
                impl_->health.totalDecoderFailures = impl_->decoders->failureCount();
                if(!decoderResult.ok())
                {
                    impl_->sessionLifetime.reset();
                    return Internal::result(decoderResult.status());
                }
            }
            impl_->captureDecoderSourceObservations = impl_->decoders != nullptr && impl_->decoders->wantsSourceObservations();
            impl_->captureParsedHidFields = impl_->decoders != nullptr && impl_->decoders->wantsParsedHidFields();

            // Reserve raw report storage only for enabled consumers.
            const bool captureDecoderReports =
                impl_->captureRawReportsRequested || (impl_->decoders != nullptr && impl_->decoders->wantsRawReports());
            impl_->configuration.captureRawReports = captureDecoderReports;
            if(captureDecoderReports)
            {
                try
                {
                    impl_->pendingRawReports.reserve(configuration.rawReportCapacity);
                    impl_->pendingRawReportFieldRanges.reserve(configuration.rawReportCapacity);
                    if(impl_->captureParsedHidFields)
                    {
                        impl_->pendingHidFields.reserve(configuration.maximumRawReportFields);
                    }
                }
                catch(const std::bad_alloc &)
                {
                    if(impl_->decoders != nullptr)
                    {
                        impl_->decoders->stop();
                    }
                    impl_->sessionLifetime.reset();
                    return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
                }
                catch(const std::length_error &)
                {
                    if(impl_->decoders != nullptr)
                    {
                        impl_->decoders->stop();
                    }
                    impl_->sessionLifetime.reset();
                    return Internal::result(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
                }
            }

            impl_->open = true;
            const OperationStatus providerStatus = Internal::initializeBackends(*impl_);
            if(!providerStatus.ok())
            {
                const auto closeResult = close();
                if(!closeResult.ok())
                {
                    return Internal::result(closeResult.status());
                }
                return Internal::result(providerStatus);
            }
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            if(impl_->decoders != nullptr)
            {
                impl_->decoders->stop();
            }
            impl_->sessionLifetime.reset();
            impl_->open = false;
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
        catch(const std::length_error &)
        {
            if(impl_->decoders != nullptr)
            {
                impl_->decoders->stop();
            }
            impl_->sessionLifetime.reset();
            impl_->open = false;
            return Internal::result(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
        }
    }

    GameWIP::Status::Types::Result<void> System::addDecoder(std::string_view id, std::unique_ptr<Decoder> decoder) noexcept
    {
        return addDecoder(id, std::move(decoder), DecoderOptions{});
    }

    GameWIP::Status::Types::Result<void> System::addDecoder(
        std::string_view id,
        std::unique_ptr<Decoder> decoder,
        const DecoderOptions &options) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        if(impl_->open)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::AlreadyOpen));
        }

        try
        {
            if(impl_->decoders != nullptr)
            {
                return impl_->decoders->add(id, std::move(decoder), options);
            }

            std::unique_ptr<Internal::DecoderManager> manager{new (std::nothrow) Internal::DecoderManager{}};
            if(manager == nullptr)
            {
                return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
            }

            const auto addResult = manager->add(id, std::move(decoder), options);
            if(!addResult.ok())
            {
                return Internal::result(addResult.status());
            }

            impl_->decoders = std::move(manager);
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<void> System::close() noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        if(!impl_->open)
        {
            return GameWIP::Status::Types::Result<void>::success();
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::result(ownerStatus);
        }

        impl_->closing = true;
        const OperationStatus providerStatus = Internal::stopProviders(*impl_);
        if(!providerStatus.ok())
        {
            return Internal::result(providerStatus);
        }

        if(impl_->decoders != nullptr)
        {
            impl_->decoders->stop();
        }

        impl_->sessionLifetime.reset();
        impl_->open = false;
        impl_->closing = false;
        releaseStorage(impl_->providers);
        releaseStorage(impl_->devices);
        releaseStorage(impl_->states);
        releaseStorage(impl_->elementSuppressionCounts);
        impl_->suppressedElementCount = 0;
        releaseStorage(impl_->exposedDevices);
        impl_->exposedDevicesValid = false;
        impl_->exposedDevicesRevision = 0;
        releaseStorage(impl_->deviceAliases);
        releaseStorage(impl_->elementAliases);
        releaseStorage(impl_->elementSourceBindings);
        releaseStorage(impl_->deviceIdentityAliases);
        releaseStorage(impl_->pendingEvents);
        releaseStorage(impl_->pendingCoalescedValueEvents);
        releaseStorage(impl_->coalescedValueEventByElementSlot);
        releaseStorage(impl_->pendingDecoderEvents);
        releaseStorage(impl_->pendingControlObservations);
        releaseStorage(impl_->pendingControlEvents);
        releaseStorage(impl_->pendingValueEvents);
        releaseStorage(impl_->logicalControlGroups);
        impl_->logicalControlGroupsRevision = 0;
        impl_->logicalControlGroupsDirty = true;
        releaseStorage(impl_->logicalValueGroups);
        releaseStorage(impl_->logicalValueCandidates);
        releaseStorage(impl_->logicalValueGroupByElementSlot);
        impl_->logicalValueGroupsRevision = 0;
        impl_->logicalValueGroupsDirty = true;
        impl_->pendingControlAggregationIncomplete = false;
        releaseStorage(impl_->pendingRawReports);
        releaseStorage(impl_->pendingHidFields);
        releaseStorage(impl_->pendingRawReportFieldRanges);
        impl_->captureParsedHidFields = false;
        impl_->decoderProcessedSequence = 0;
        impl_->decoderRawReportCursor = 0;
        std::string{}.swap(impl_->pendingTextUtf8);
        impl_->pendingDecoderFailure = {};
        impl_->captureRawReportsRequested = false;
        impl_->captureDecoderSourceObservations = false;
        releaseStorage(impl_->backendStatuses);
        releaseStorage(impl_->backendPriorities);
        releaseStorage(impl_->invalidReportFailures);
        releaseStorage(impl_->backendFailureDetails);
        impl_->textEnabled = false;
        impl_->configuration = {};
        impl_->nextBackendRegistrationOrder = 1;
        impl_->health.activeDeviceCount = 0;
        return GameWIP::Status::Types::Result<void>::success();
    }

    bool System::isOpen() const noexcept
    {
        return impl_ != nullptr && impl_->open;
    }

    bool System::ownedByCurrentThread() const noexcept
    {
        return impl_ != nullptr && impl_->open && !impl_->closing && impl_->ownerThread == std::this_thread::get_id();
    }

} // namespace GameWIP::Input
