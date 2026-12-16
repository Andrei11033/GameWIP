/// @file system.cpp
/// @brief Implements the portable owner-thread-affine Input system.

#include "input/internal/system_state.h"
#include "input/internal/control_identity.h"
#include "input/internal/results.h"
#include "input/internal/provider_registry.h"
#include "input/internal/value.h"
#include "input/internal/helpers/backend_writer_helpers.h"
#include "input/decoder.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace GameWIP::Input
{
    namespace
    {
        std::atomic<std::uint64_t> nextSystemInstance{1};

        using StatusCode = GameWIP::Status::Types::Code;
        using OperationStatus = GameWIP::Status::Types::Status;

        [[nodiscard]] OperationStatus status(StatusCode code) noexcept
        {
            return OperationStatus(code);
        }

        template <typename State> [[nodiscard]] OperationStatus requireOwner(const State &state) noexcept
        {
            if(!state.open)
            {
                return {};
            }
            return state.ownerThread == std::this_thread::get_id() ? OperationStatus{} : status(StatusCode::ResourceBusy);
        }

        template <typename State> [[nodiscard]] OperationStatus requireOpenOwner(const State &state) noexcept
        {
            if(!state.open)
            {
                return status(StatusCode::NotOpen);
            }
            if(state.closing)
            {
                return status(StatusCode::ResourceBusy);
            }
            return state.ownerThread == std::this_thread::get_id() ? OperationStatus{} : status(StatusCode::ResourceBusy);
        }

        struct LogicalControlPublicationGuard
        {
            Internal::SystemState &state;
            bool published = false;

            ~LogicalControlPublicationGuard()
            {
                if(!published)
                {
                    state.logicalControlGroupsDirty = true;
                }
            }
        };

        [[nodiscard]] bool aggregateElementEvent(const Internal::SystemState &state, const Types::Event &event) noexcept
        {
            if(event.kind != Types::EventKind::ElementChanged && event.kind != Types::EventKind::ElementRepeated &&
               event.kind != Types::EventKind::ElementInvalidated)
            {
                return false;
            }

            const Types::ElementEvent *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
            if(elementEvent == nullptr)
            {
                return false;
            }

            const Types::ElementId id = state.resolveElementId(elementEvent->id);
            if(id.slot == 0)
            {
                return false;
            }

            const std::size_t slotIndex = static_cast<std::size_t>(id.slot - 1U);
            if(slotIndex < state.logicalValueGroupByElementSlot.size() &&
               state.logicalValueGroupByElementSlot[slotIndex] < state.logicalValueGroups.size())
            {
                return true;
            }

            if(state.pendingControlAggregationIncomplete && event.kind != Types::EventKind::ElementRepeated)
            {
                return false;
            }

            const Types::ElementInfo *element = state.findElement(id);
            return element != nullptr && element->kind == Types::ValueKind::Boolean && element->reporting == Types::ReportingMode::Absolute &&
                   Internal::aggregateControlIdentity(*element).has_value();
        }

        void presentLogicalElementEvent(const Internal::SystemState &state, Types::Event &event) noexcept
        {
            if(event.kind != Types::EventKind::ElementChanged && event.kind != Types::EventKind::ElementRepeated &&
               event.kind != Types::EventKind::ElementInvalidated)
            {
                return;
            }

            Types::ElementEvent *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
            if(elementEvent == nullptr)
            {
                return;
            }

            const Types::ElementInfo *element = state.findElement(elementEvent->id);
            if(element != nullptr)
            {
                elementEvent->value = Internal::logicalValue(elementEvent->value, *element);
                if(elementEvent->previousKnown)
                {
                    elementEvent->previousValue = Internal::logicalValue(elementEvent->previousValue, *element);
                }
            }
        }

    } // namespace

    /// ------------------------------------------------------------
    /// Event queue and descriptor lookup
    /// ------------------------------------------------------------

    void Internal::SystemState::appendEvent(Types::Event event) noexcept
    {
        if(const Types::ElementEvent *element = std::get_if<Types::ElementEvent>(&event.data); element != nullptr && isElementSuppressed(element->id))
        {
            return;
        }

        const Types::ElementEvent *sourceElement = std::get_if<Types::ElementEvent>(&event.data);
        const Types::ValueKind sourceValueKind = sourceElement == nullptr ? Types::ValueKind::None : Internal::valueKind(sourceElement->value);
        const bool coalesceValue = !configuration.captureSourceDetails && !captureDecoderSourceObservations && sourceElement != nullptr &&
                                   sourceValueKind != Types::ValueKind::Boolean && sourceValueKind != Types::ValueKind::None &&
                                   (event.kind == Types::EventKind::ElementChanged || event.kind == Types::EventKind::ElementRepeated ||
                                    event.kind == Types::EventKind::ElementInvalidated);

        PendingControlObservation controlObservation{};
        bool hasControlObservation = false;
        if(event.kind == Types::EventKind::ElementChanged || event.kind == Types::EventKind::ElementInvalidated)
        {
            if(const Types::ElementEvent *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
               elementEvent != nullptr && std::holds_alternative<bool>(elementEvent->value))
            {
                // Numeric controls (including high-rate sensors) cannot produce
                // logical Boolean transitions, so skip descriptor lookup for them.
                const Types::ElementInfo *element = findElement(elementEvent->id);
                const std::optional<Types::ControlIdentity> identity =
                    element == nullptr ? std::nullopt : Internal::aggregateControlIdentity(*element);
                if(element != nullptr && identity.has_value() && element->kind == Types::ValueKind::Boolean &&
                   element->reporting == Types::ReportingMode::Absolute)
                {
                    const bool *previous = elementEvent->previousKnown ? std::get_if<bool>(&elementEvent->previousValue) : nullptr;
                    const bool *current = event.kind == Types::EventKind::ElementChanged ? std::get_if<bool>(&elementEvent->value) : nullptr;
                    controlObservation = {
                        .timestamp = event.timestamp,
                        .element = element->id,
                        .device = resolveDeviceId(element->id.device),
                        .identity = *identity,
                        .cause = event.cause,
                        .previousKnown = previous != nullptr,
                        .previousActive = previous != nullptr && *previous,
                        .currentKnown = current != nullptr,
                        .currentActive = current != nullptr && *current,
                    };
                    hasControlObservation = true;
                }
            }
        }

        if(!coalesceValue && pendingEvents.size() >= configuration.eventCapacity - pendingCoalescedValueEvents.size())
        {
            ++pendingDroppedEvents;
            ++health.totalDroppedEvents;
            pendingDiscontinuity = true;
            if(hasControlObservation)
            {
                logicalControlGroupsDirty = true;
                pendingControlAggregationIncomplete = true;
            }
            return;
        }

        if(event.timestamp.receivedAt == Types::Clock::time_point{})
        {
            event.timestamp.receivedAt = Types::Clock::now();
        }

        if(coalesceValue)
        {
            appendCoalescedValueEvent(std::move(event));
            return;
        }

        event.sequence = nextSequence++;
        controlObservation.sequence = event.sequence;
        controlObservation.timestamp = event.timestamp;
        const bool retainInvalidation = hasControlObservation && event.kind == Types::EventKind::ElementInvalidated;

        try
        {
            pendingEvents.push_back(std::move(event));
            if(hasControlObservation)
            {
                try
                {
                    pendingControlObservations.push_back(controlObservation);
                    if(retainInvalidation)
                    {
                        ++pendingControlInvalidationEvents;
                    }
                }
                catch(const std::bad_alloc &)
                {
                    pendingEvents.pop_back();
                    ++pendingDroppedEvents;
                    ++health.totalDroppedEvents;
                    pendingDiscontinuity = true;
                    logicalControlGroupsDirty = true;
                    pendingControlAggregationIncomplete = true;
                }
            }
        }
        catch(const std::bad_alloc &)
        {
            ++pendingDroppedEvents;
            ++health.totalDroppedEvents;
            pendingDiscontinuity = true;
            if(hasControlObservation)
            {
                logicalControlGroupsDirty = true;
                pendingControlAggregationIncomplete = true;
            }
        }
    }

    void Internal::SystemState::appendCoalescedValueEvent(Types::Event event) noexcept
    {
        constexpr std::size_t kNoEventIndex = static_cast<std::size_t>(-1);
        const Types::ElementEvent *incoming = std::get_if<Types::ElementEvent>(&event.data);
        if(incoming == nullptr || incoming->id.slot == 0)
        {
            return;
        }

        const std::size_t slotIndex = static_cast<std::size_t>(incoming->id.slot - 1U);
        try
        {
            if(slotIndex >= coalescedValueEventByElementSlot.size())
            {
                coalescedValueEventByElementSlot.resize(slotIndex + 1U, kNoEventIndex);
            }
        }
        catch(const std::bad_alloc &)
        {
            ++pendingDroppedEvents;
            ++health.totalDroppedEvents;
            pendingDiscontinuity = true;
            return;
        }
        catch(const std::length_error &)
        {
            ++pendingDroppedEvents;
            ++health.totalDroppedEvents;
            pendingDiscontinuity = true;
            return;
        }

        const std::size_t existingIndex = coalescedValueEventByElementSlot[slotIndex];
        if(existingIndex != kNoEventIndex && existingIndex < pendingCoalescedValueEvents.size())
        {
            Types::Event &retainedEvent = pendingCoalescedValueEvents[existingIndex];
            Types::ElementEvent *retained = std::get_if<Types::ElementEvent>(&retainedEvent.data);
            if(retained != nullptr && resolveElementId(retained->id) == resolveElementId(incoming->id))
            {
                const Types::Value previousValue = retained->previousValue;
                const bool previousKnown = retained->previousKnown;
                if(slotIndex < states.size() && states[slotIndex].id == incoming->id &&
                   states[slotIndex].reporting == Types::ReportingMode::Relative && event.kind != Types::EventKind::ElementInvalidated)
                {
                    if(states[slotIndex].validity == Types::ValueValidity::Valid)
                    {
                        retained->value = states[slotIndex].value;
                    }
                    else
                    {
                        retained->value = incoming->value;
                    }
                }
                else
                {
                    retained->value = incoming->value;
                }
                retained->previousValue = previousValue;
                retained->previousKnown = previousKnown;
                retainedEvent.sequence = nextSequence++;
                retainedEvent.timestamp = event.timestamp;
                retainedEvent.kind = event.kind;
                retainedEvent.cause = event.cause;
                return;
            }
        }

        if(pendingCoalescedValueEvents.size() >= configuration.eventCapacity - pendingEvents.size())
        {
            ++pendingDroppedEvents;
            ++health.totalDroppedEvents;
            pendingDiscontinuity = true;
            return;
        }

        try
        {
            pendingCoalescedValueEvents.push_back(std::move(event));
            pendingCoalescedValueEvents.back().sequence = nextSequence++;
            coalescedValueEventByElementSlot[slotIndex] = pendingCoalescedValueEvents.size() - 1U;
        }
        catch(const std::bad_alloc &)
        {
            ++pendingDroppedEvents;
            ++health.totalDroppedEvents;
            pendingDiscontinuity = true;
        }
        catch(const std::length_error &)
        {
            ++pendingDroppedEvents;
            ++health.totalDroppedEvents;
            pendingDiscontinuity = true;
        }
    }

    void Internal::SystemState::rebuildCoalescedValueEventIndex() noexcept
    {
        constexpr std::size_t kNoEventIndex = static_cast<std::size_t>(-1);
        std::fill(coalescedValueEventByElementSlot.begin(), coalescedValueEventByElementSlot.end(), kNoEventIndex);
        for(std::size_t index = 0; index < pendingCoalescedValueEvents.size(); ++index)
        {
            const Types::ElementEvent *element = std::get_if<Types::ElementEvent>(&pendingCoalescedValueEvents[index].data);
            if(element == nullptr || element->id.slot == 0)
            {
                continue;
            }

            const std::size_t slotIndex = static_cast<std::size_t>(element->id.slot - 1U);
            try
            {
                if(slotIndex >= coalescedValueEventByElementSlot.size())
                {
                    coalescedValueEventByElementSlot.resize(slotIndex + 1U, kNoEventIndex);
                }
                coalescedValueEventByElementSlot[slotIndex] = index;
            }
            catch(const std::bad_alloc &)
            {
                coalescedValueEventByElementSlot.clear();
                return;
            }
            catch(const std::length_error &)
            {
                coalescedValueEventByElementSlot.clear();
                return;
            }
        }
    }

    void Internal::SystemState::appendDecoderEvent(Types::Event event) noexcept
    {
        if(pendingDecoderEvents.size() >= configuration.eventCapacity)
        {
            ++pendingDroppedObservations;
            ++health.totalDroppedObservations;
            pendingDiscontinuity = true;
            return;
        }

        if(event.timestamp.receivedAt == Types::Clock::time_point{})
        {
            event.timestamp.receivedAt = Types::Clock::now();
        }
        event.sequence = nextSequence;

        try
        {
            pendingDecoderEvents.push_back(std::move(event));
            ++nextSequence;
        }
        catch(const std::bad_alloc &)
        {
            ++pendingDroppedObservations;
            ++health.totalDroppedObservations;
            pendingDiscontinuity = true;
        }
    }

    std::size_t Internal::SystemState::findDeviceIndex(Types::DeviceId id) const noexcept
    {
        id = resolveDeviceId(id);

        for(std::size_t index = 0; index < devices.size(); ++index)
        {
            if(devices[index].id == id)
            {
                return index;
            }
        }

        return devices.size();
    }

    Types::DeviceId Internal::SystemState::resolveDeviceId(Types::DeviceId id) const noexcept
    {
        for(std::size_t pass = 0; pass < deviceAliases.size(); ++pass)
        {
            const auto alias = std::find_if(
                deviceAliases.begin(),
                deviceAliases.end(),
                [id](const auto &entry)
                {
                    return entry.first == id;
                });
            if(alias == deviceAliases.end() || alias->second == id)
            {
                break;
            }
            id = alias->second;
        }

        return id;
    }

    Types::ElementId Internal::SystemState::resolveElementId(Types::ElementId id) const noexcept
    {
        for(std::size_t pass = 0; pass < elementAliases.size(); ++pass)
        {
            const auto alias = std::find_if(
                elementAliases.begin(),
                elementAliases.end(),
                [id](const auto &entry)
                {
                    return entry.first == id;
                });
            if(alias == elementAliases.end() || alias->second == id)
            {
                break;
            }
            id = alias->second;
        }

        return id;
    }

    std::pair<std::size_t, std::size_t> Internal::SystemState::findElementIndex(Types::ElementId id) const noexcept
    {
        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);
        const std::size_t deviceIndex = findDeviceIndex(id.device);
        if(deviceIndex == devices.size())
        {
            return {devices.size(), 0};
        }
        const auto &elements = devices[deviceIndex].elements;

        for(std::size_t elementIndex = 0; elementIndex < elements.size(); ++elementIndex)
        {
            if(elements[elementIndex].id == id)
            {
                return {deviceIndex, elementIndex};
            }
        }

        return {devices.size(), elements.size()};
    }

    std::size_t Internal::SystemState::findStateIndex(Types::ElementId id) const noexcept
    {
        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);

        if(!id.isValid() || id.device.instance != instance || id.slot == 0)
        {
            return states.size();
        }

        const std::size_t index = static_cast<std::size_t>(id.slot - 1);
        return index < states.size() && states[index].id == id ? index : states.size();
    }

    Types::ElementInfo *Internal::SystemState::findElement(Types::ElementId id) noexcept
    {
        const auto [deviceIndex, elementIndex] = findElementIndex(id);
        return deviceIndex == devices.size() ? nullptr : &devices[deviceIndex].elements[elementIndex];
    }

    const Types::ElementInfo *Internal::SystemState::findElement(Types::ElementId id) const noexcept
    {
        const auto [deviceIndex, elementIndex] = findElementIndex(id);
        return deviceIndex == devices.size() ? nullptr : &devices[deviceIndex].elements[elementIndex];
    }

    /// ------------------------------------------------------------
    /// System lifecycle and frame capture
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
            return Internal::result(status(StatusCode::OutOfMemory));
        }

        if(impl_->open)
        {
            return Internal::result(
                impl_->ownerThread == std::this_thread::get_id() ? status(StatusCode::AlreadyOpen) : status(StatusCode::ResourceBusy));
        }

        // Validate queue capacities before allocating session state.
        impl_->captureRawReportsRequested = configuration.captureRawReports;
        impl_->captureParsedHidFields = impl_->decoders != nullptr && impl_->decoders->requestsParsedHidFields();
        const bool captureRawReports = impl_->captureRawReportsRequested || (impl_->decoders != nullptr && impl_->decoders->requestsRawReports());
        if(configuration.eventCapacity == 0 || configuration.maximumPendingTextBytes == 0 ||
           (captureRawReports && (configuration.rawReportCapacity == 0 || configuration.maximumRawReportBytes == 0)) ||
           (impl_->captureParsedHidFields && configuration.maximumRawReportFields == 0))
        {
            return Internal::result(status(StatusCode::InvalidArgument));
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
            impl_->pendingControlInvalidationEvents = 0;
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
                    return Internal::result(status(StatusCode::OutOfMemory));
                }
                catch(const std::length_error &)
                {
                    if(impl_->decoders != nullptr)
                    {
                        impl_->decoders->stop();
                    }
                    impl_->sessionLifetime.reset();
                    return Internal::result(status(StatusCode::SizeLimitExceeded));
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
            return Internal::result(status(StatusCode::OutOfMemory));
        }
        catch(const std::length_error &)
        {
            if(impl_->decoders != nullptr)
            {
                impl_->decoders->stop();
            }
            impl_->sessionLifetime.reset();
            impl_->open = false;
            return Internal::result(status(StatusCode::SizeLimitExceeded));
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
            return Internal::result(status(StatusCode::OutOfMemory));
        }

        if(impl_->open)
        {
            return Internal::result(status(StatusCode::AlreadyOpen));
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
                return Internal::result(status(StatusCode::OutOfMemory));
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
            return Internal::result(status(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<void> System::close() noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(status(StatusCode::OutOfMemory));
        }

        if(!impl_->open)
        {
            return GameWIP::Status::Types::Result<void>::success();
        }

        const OperationStatus ownerStatus = requireOwner(*impl_);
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
        impl_->pendingEvents.clear();
        impl_->pendingCoalescedValueEvents.clear();
        impl_->coalescedValueEventByElementSlot.clear();
        impl_->pendingDecoderEvents.clear();
        impl_->pendingControlObservations.clear();
        impl_->pendingControlEvents.clear();
        impl_->pendingValueEvents.clear();
        impl_->pendingControlInvalidationEvents = 0;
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
        impl_->captureRawReportsRequested = false;
        impl_->captureDecoderSourceObservations = false;
        impl_->backendStatuses.clear();
        impl_->backendPriorities.clear();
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

    Types::CaptureResult System::capture(Types::Frame &destination) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<Types::CaptureInfo>(ownerStatus);
        }

        if(!impl_->pendingDecoderFailure.ok())
        {
            const OperationStatus decoderStatus = impl_->pendingDecoderFailure;
            impl_->pendingDecoderFailure = {};
            return Internal::failedResult<Types::CaptureInfo>(decoderStatus);
        }

        // Collect native input before publishing this frame.
        (void)Internal::captureProviders(*impl_);

        if(!impl_->pendingDecoderFailure.ok())
        {
            const OperationStatus decoderStatus = impl_->pendingDecoderFailure;
            impl_->pendingDecoderFailure = {};
            return Internal::failedResult<Types::CaptureInfo>(decoderStatus);
        }

        try
        {
            LogicalControlPublicationGuard logicalControlPublication{*impl_};

            // Let opted-in decoders inspect and propose changes before frame publication.
            if(impl_->decoders != nullptr)
            {
                const OperationStatus decoderStatus = Internal::processDecoders(*impl_);
                if(!decoderStatus.ok())
                {
                    return Internal::failedResult<Types::CaptureInfo>(decoderStatus);
                }
            }

            {
                const OperationStatus controlEventStatus = impl_->prepareLogicalControlEvents();
                if(!controlEventStatus.ok())
                {
                    return Internal::failedResult<Types::CaptureInfo>(controlEventStatus);
                }
            }

            {
                const OperationStatus valueEventStatus = impl_->prepareLogicalValueEvents();
                if(!valueEventStatus.ok())
                {
                    return Internal::failedResult<Types::CaptureInfo>(valueEventStatus);
                }
            }
            std::sort(
                impl_->pendingValueEvents.begin(),
                impl_->pendingValueEvents.end(),
                [](const Types::Event &left, const Types::Event &right)
                {
                    if(left.sequence != right.sequence)
                    {
                        return left.sequence < right.sequence;
                    }
                    const Types::ControlValueEvent *leftValue = std::get_if<Types::ControlValueEvent>(&left.data);
                    const Types::ControlValueEvent *rightValue = std::get_if<Types::ControlValueEvent>(&right.data);
                    if(leftValue == nullptr || rightValue == nullptr)
                    {
                        return left.kind < right.kind;
                    }
                    return Internal::logicalControlKey(leftValue->device, leftValue->identity) <
                           Internal::logicalControlKey(rightValue->device, rightValue->identity);
                });

            // Count optional source details before reserving frame storage.
            const bool captureSourceDetails = impl_->configuration.captureSourceDetails;
            const bool captureDeviceStates = impl_->configuration.captureDeviceStates;
            const bool captureControlStates = impl_->configuration.captureControlStates;
            std::size_t visibleStateCount = 0;
            std::size_t visibleComponentCount = 0;
            if(captureSourceDetails)
            {
                for(std::size_t index = 0; index < impl_->states.size(); ++index)
                {
                    if(index < impl_->elementSuppressionCounts.size() && impl_->elementSuppressionCounts[index] != 0)
                    {
                        continue;
                    }

                    ++visibleStateCount;
                    const std::size_t componentCount = Internal::componentCount(Internal::valueKind(impl_->states[index].value));
                    if(componentCount > std::numeric_limits<std::size_t>::max() - visibleComponentCount)
                    {
                        return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
                    }
                    visibleComponentCount += componentCount;
                }
            }
            if(visibleStateCount == std::numeric_limits<std::size_t>::max())
            {
                return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
            }
            const bool allStatesVisible = visibleStateCount == impl_->states.size();
            std::size_t logicalControlStateCount = 0;
            if(captureControlStates &&
               impl_->logicalControlGroups.size() > std::numeric_limits<std::size_t>::max() - impl_->logicalValueGroups.size())
            {
                return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
            }
            if(captureControlStates)
            {
                logicalControlStateCount = impl_->logicalControlGroups.size() + impl_->logicalValueGroups.size();
            }
            const std::size_t frameDeviceStateCount = captureDeviceStates ? impl_->devices.size() : 0;

            // Prepare replacement capacities before changing the caller's frame.
            Types::Frame replacementStorage{};
            if(impl_->pendingCoalescedValueEvents.size() > std::numeric_limits<std::size_t>::max() - impl_->pendingEvents.size())
            {
                return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
            }
            std::size_t frameEventCapacity = impl_->pendingEvents.size() + impl_->pendingCoalescedValueEvents.size();
            std::size_t suppressedEventCount = 0;
            for(const Types::Event &event : impl_->pendingEvents)
            {
                suppressedEventCount += static_cast<std::size_t>(aggregateElementEvent(*impl_, event));
            }
            for(const Types::Event &event : impl_->pendingCoalescedValueEvents)
            {
                suppressedEventCount += static_cast<std::size_t>(aggregateElementEvent(*impl_, event));
            }
            if(suppressedEventCount > frameEventCapacity)
            {
                return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
            }
            frameEventCapacity -= suppressedEventCount;
            if(impl_->pendingControlEvents.size() > std::numeric_limits<std::size_t>::max() - impl_->pendingValueEvents.size())
            {
                return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
            }
            const std::size_t generatedEventCount = impl_->pendingControlEvents.size() + impl_->pendingValueEvents.size();
            if(generatedEventCount > std::numeric_limits<std::size_t>::max() - frameEventCapacity)
            {
                return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
            }
            frameEventCapacity += generatedEventCount;
            if(impl_->pendingEvents.capacity() < impl_->configuration.eventCapacity)
            {
                impl_->pendingEvents.reserve(impl_->configuration.eventCapacity);
            }
            if(impl_->textEnabled && impl_->pendingTextUtf8.capacity() < impl_->configuration.maximumPendingTextBytes)
            {
                impl_->pendingTextUtf8.reserve(impl_->configuration.maximumPendingTextBytes);
            }

            if(destination.events_.capacity() < frameEventCapacity)
            {
                replacementStorage.events_.reserve(frameEventCapacity);
            }
            if(captureSourceDetails && destination.sourceEvents_.capacity() < impl_->pendingEvents.size())
            {
                replacementStorage.sourceEvents_.reserve(impl_->pendingEvents.size());
            }
            if(captureControlStates && destination.controlStates_.capacity() < logicalControlStateCount)
            {
                replacementStorage.controlStates_.reserve(logicalControlStateCount);
            }
            if(captureDeviceStates && destination.deviceStates_.capacity() < frameDeviceStateCount)
            {
                replacementStorage.deviceStates_.reserve(frameDeviceStateCount);
            }
            if(captureSourceDetails && destination.states_.capacity() < visibleStateCount)
            {
                replacementStorage.states_.reserve(visibleStateCount);
            }
            const bool changeSummaryStorageNeeded = captureSourceDetails && (destination.componentOffsets_.capacity() < visibleStateCount + 1U ||
                                                                             destination.elementChanges_.capacity() < visibleStateCount ||
                                                                             destination.componentChanges_.capacity() < visibleComponentCount);
            if(changeSummaryStorageNeeded)
            {
                replacementStorage.reserveChangeSummaryStorage(visibleStateCount, visibleComponentCount);
            }
            if(impl_->captureRawReportsRequested && destination.rawReports_.capacity() < impl_->configuration.rawReportCapacity)
            {
                replacementStorage.rawReports_.reserve(impl_->configuration.rawReportCapacity);
            }
            if(impl_->textEnabled && destination.textUtf8_.capacity() < impl_->configuration.maximumPendingTextBytes)
            {
                replacementStorage.textUtf8_.reserve(impl_->configuration.maximumPendingTextBytes);
            }

            // Commit prepared capacities only after every allocation succeeds.
            if(destination.events_.capacity() < frameEventCapacity)
            {
                destination.events_.swap(replacementStorage.events_);
            }
            if(captureSourceDetails && destination.sourceEvents_.capacity() < impl_->pendingEvents.size())
            {
                destination.sourceEvents_.swap(replacementStorage.sourceEvents_);
            }
            if(!captureControlStates || destination.controlStates_.capacity() < logicalControlStateCount)
            {
                destination.controlStates_.swap(replacementStorage.controlStates_);
            }
            if(!captureDeviceStates || destination.deviceStates_.capacity() < frameDeviceStateCount)
            {
                destination.deviceStates_.swap(replacementStorage.deviceStates_);
            }
            if(captureSourceDetails && destination.states_.capacity() < visibleStateCount)
            {
                destination.states_.swap(replacementStorage.states_);
            }
            if(changeSummaryStorageNeeded)
            {
                if(destination.componentOffsets_.capacity() < visibleStateCount + 1U)
                {
                    destination.componentOffsets_.swap(replacementStorage.componentOffsets_);
                }
                if(destination.elementChanges_.capacity() < visibleStateCount)
                {
                    destination.elementChanges_.swap(replacementStorage.elementChanges_);
                }
                if(destination.componentChanges_.capacity() < visibleComponentCount)
                {
                    destination.componentChanges_.swap(replacementStorage.componentChanges_);
                }
            }
            if(impl_->captureRawReportsRequested && destination.rawReports_.capacity() < impl_->configuration.rawReportCapacity)
            {
                destination.rawReports_.swap(replacementStorage.rawReports_);
            }
            if(impl_->textEnabled && destination.textUtf8_.capacity() < impl_->configuration.maximumPendingTextBytes)
            {
                destination.textUtf8_.swap(replacementStorage.textUtf8_);
            }

            destination.states_.clear();
            destination.sourceEvents_.clear();
            if(captureSourceDetails)
            {
                if(allStatesVisible)
                {
                    destination.states_ = impl_->states;
                }
                else
                {
                    for(std::size_t index = 0; index < impl_->states.size(); ++index)
                    {
                        if(index < impl_->elementSuppressionCounts.size() && impl_->elementSuppressionCounts[index] != 0)
                        {
                            continue;
                        }
                        destination.states_.push_back(impl_->states[index]);
                    }
                }

                for(const Types::Event &event : impl_->pendingEvents)
                {
                    destination.sourceEvents_.push_back(event);
                }

                destination.buildChangeSummaries(destination.states_, destination.sourceEvents_);
            }
            else
            {
                destination.elementChanges_.clear();
                destination.componentOffsets_.clear();
                destination.componentChanges_.clear();
            }

            destination.controlStates_.clear();
            destination.deviceStates_.clear();
            if(captureDeviceStates)
            {
                for(const Types::DeviceInfo &device : impl_->devices)
                {
                    destination.deviceStates_.push_back({
                        .id = impl_->resolveDeviceId(device.id),
                        .categories = device.categories,
                        .connected = device.connected,
                    });
                }
            }
            if(captureControlStates)
            {
                for(const Internal::LogicalControlGroup &group : impl_->logicalControlGroups)
                {
                    destination.controlStates_.push_back({
                        .device = group.device,
                        .identity = group.identity,
                        .active = group.activeSources != 0,
                        .kind = Types::ValueKind::Boolean,
                        .reporting = Types::ReportingMode::Absolute,
                        .value = group.activeSources != 0,
                        .validity = group.currentlyPresent ? Types::ValueValidity::Valid : Types::ValueValidity::Unavailable,
                    });
                }
                for(const Internal::LogicalValueGroup &group : impl_->logicalValueGroups)
                {
                    const bool currentValueKnown = group.currentValidity == Types::ValueValidity::Valid;
                    const Types::ElementId valueElement = currentValueKnown ? group.currentSelectedElement : group.selectedElement;
                    const Types::Value &sourceValue = currentValueKnown ? group.currentValue : group.value;
                    const Types::ElementInfo *element = valueElement.isValid() ? impl_->findElement(valueElement) : nullptr;
                    const Types::Value presentedValue = element == nullptr ? sourceValue : Internal::logicalValue(sourceValue, *element);
                    destination.controlStates_.push_back({
                        .device = group.device,
                        .identity = group.identity,
                        .kind = Internal::valueKind(presentedValue),
                        .reporting = currentValueKnown ? group.currentReporting : group.reporting,
                        .value = presentedValue,
                        .validity = group.currentValidity,
                    });
                }
                std::sort(
                    destination.controlStates_.begin(),
                    destination.controlStates_.end(),
                    [](const Types::ControlState &left, const Types::ControlState &right)
                    {
                        const auto leftKey = Internal::logicalControlKey(left.device, left.identity);
                        const auto rightKey = Internal::logicalControlKey(right.device, right.identity);
                        if(leftKey != rightKey)
                        {
                            return leftKey < rightKey;
                        }
                        if(left.kind != right.kind)
                        {
                            return left.kind < right.kind;
                        }
                        return left.reporting < right.reporting;
                    });

                for(const Types::Event &event : impl_->pendingControlEvents)
                {
                    if(event.kind != Types::EventKind::ControlChanged)
                    {
                        continue;
                    }

                    const Types::ControlEvent *transition = std::get_if<Types::ControlEvent>(&event.data);
                    if(transition == nullptr)
                    {
                        continue;
                    }

                    const auto key = Internal::logicalControlKey(transition->device, transition->identity);
                    auto state = std::lower_bound(
                        destination.controlStates_.begin(),
                        destination.controlStates_.end(),
                        key,
                        [](const Types::ControlState &candidate, const auto &searchKey)
                        {
                            return Internal::logicalControlKey(candidate.device, candidate.identity) < searchKey;
                        });
                    while(state != destination.controlStates_.end() && Internal::logicalControlKey(state->device, state->identity) == key &&
                          state->kind != Types::ValueKind::Boolean)
                    {
                        ++state;
                    }
                    if(state == destination.controlStates_.end() || Internal::logicalControlKey(state->device, state->identity) != key)
                    {
                        continue;
                    }

                    std::uint32_t &count = transition->active ? state->pressCount : state->releaseCount;
                    if(count != std::numeric_limits<std::uint32_t>::max())
                    {
                        ++count;
                    }
                }
            }
            destination.sequence_ = impl_->nextSequence++;
            destination.deviceRevision_ = impl_->deviceRevision;
            destination.capturedAt_ = Types::Clock::now();
            destination.discontinuity_ = impl_->pendingDiscontinuity;
            destination.droppedEvents_ = impl_->pendingDroppedEvents;
            destination.droppedObservations_ = impl_->pendingDroppedObservations;

            // Publish one logical event per identified control and keep source reports only when requested.
            {
                destination.events_.clear();
                std::sort(
                    impl_->pendingCoalescedValueEvents.begin(),
                    impl_->pendingCoalescedValueEvents.end(),
                    [](const Types::Event &left, const Types::Event &right)
                    {
                        return left.sequence < right.sequence;
                    });
                std::size_t controlEventIndex = 0;
                std::size_t valueEventIndex = 0;
                std::size_t eventIndex = 0;
                std::size_t coalescedEventIndex = 0;
                const auto appendNextLogicalEvent = [&]
                {
                    const bool haveControlEvent = controlEventIndex < impl_->pendingControlEvents.size();
                    const bool haveValueEvent = valueEventIndex < impl_->pendingValueEvents.size();
                    if(haveControlEvent && (!haveValueEvent || impl_->pendingControlEvents[controlEventIndex].sequence <=
                                                                   impl_->pendingValueEvents[valueEventIndex].sequence))
                    {
                        destination.events_.push_back(std::move(impl_->pendingControlEvents[controlEventIndex++]));
                    }
                    else if(haveValueEvent)
                    {
                        destination.events_.push_back(std::move(impl_->pendingValueEvents[valueEventIndex++]));
                    }
                };

                while(eventIndex < impl_->pendingEvents.size() || coalescedEventIndex < impl_->pendingCoalescedValueEvents.size() ||
                      controlEventIndex < impl_->pendingControlEvents.size() || valueEventIndex < impl_->pendingValueEvents.size())
                {
                    const bool haveEvent = eventIndex < impl_->pendingEvents.size();
                    const bool haveCoalescedEvent = coalescedEventIndex < impl_->pendingCoalescedValueEvents.size();
                    const bool haveControlEvent = controlEventIndex < impl_->pendingControlEvents.size();
                    const bool haveValueEvent = valueEventIndex < impl_->pendingValueEvents.size();
                    const std::uint64_t nextSourceSequence =
                        !haveCoalescedEvent ? (haveEvent ? impl_->pendingEvents[eventIndex].sequence : std::numeric_limits<std::uint64_t>::max())
                        : !haveEvent        ? impl_->pendingCoalescedValueEvents[coalescedEventIndex].sequence
                                            : std::min(impl_->pendingEvents[eventIndex].sequence,
                                                       impl_->pendingCoalescedValueEvents[coalescedEventIndex].sequence);
                    const std::uint64_t nextLogicalSequence =
                        !haveControlEvent ? (haveValueEvent ? impl_->pendingValueEvents[valueEventIndex].sequence
                                                            : std::numeric_limits<std::uint64_t>::max())
                        : !haveValueEvent ? impl_->pendingControlEvents[controlEventIndex].sequence
                                          : std::min(impl_->pendingControlEvents[controlEventIndex].sequence,
                                                     impl_->pendingValueEvents[valueEventIndex].sequence);

                    if((haveControlEvent || haveValueEvent) &&
                       ((!haveEvent && !haveCoalescedEvent) || nextLogicalSequence <= nextSourceSequence))
                    {
                        appendNextLogicalEvent();
                        continue;
                    }

                    const bool takeCoalescedEvent = haveCoalescedEvent &&
                                                    (!haveEvent || impl_->pendingCoalescedValueEvents[coalescedEventIndex].sequence <
                                                                       impl_->pendingEvents[eventIndex].sequence);
                    Types::Event &event = takeCoalescedEvent ? impl_->pendingCoalescedValueEvents[coalescedEventIndex++]
                                                            : impl_->pendingEvents[eventIndex++];
                    if(!aggregateElementEvent(*impl_, event))
                    {
                        presentLogicalElementEvent(*impl_, event);
                        destination.events_.push_back(std::move(event));
                    }
                }
            }
            if(impl_->captureRawReportsRequested)
            {
                destination.rawReports_.swap(impl_->pendingRawReports);
            }
            else
            {
                destination.rawReports_.clear();
                impl_->pendingRawReports.clear();
            }
            destination.textUtf8_.swap(impl_->pendingTextUtf8);

            impl_->commitLogicalValueState();

            // Drop aggregate groups for removed controls after their final frame was published.
            impl_->logicalControlGroups.erase(
                std::remove_if(
                    impl_->logicalControlGroups.begin(),
                    impl_->logicalControlGroups.end(),
                    [](const Internal::LogicalControlGroup &group)
                    {
                        return !group.currentlyPresent;
                    }),
                impl_->logicalControlGroups.end());

            impl_->pendingEvents.clear();
            impl_->pendingCoalescedValueEvents.clear();
            impl_->pendingDecoderEvents.clear();
            impl_->pendingControlObservations.clear();
            impl_->pendingControlEvents.clear();
            impl_->pendingValueEvents.clear();
            impl_->pendingControlInvalidationEvents = 0;
            impl_->pendingControlAggregationIncomplete = false;
            impl_->pendingRawReports.clear();
            impl_->pendingHidFields.clear();
            impl_->pendingRawReportFieldRanges.clear();
            impl_->decoderProcessedSequence = 0;
            impl_->decoderRawReportCursor = 0;
            impl_->pendingTextUtf8.clear();
            impl_->pendingDecoderFailure = {};

            // Reset transition counters and numeric relative values for the next frame.
            for(Types::ElementState &state : impl_->states)
            {
                if(state.reporting == Types::ReportingMode::Relative && Internal::valueKind(state.value) != Types::ValueKind::Boolean)
                {
                    state.value = Internal::zeroValue(Internal::valueKind(state.value));
                }

                state.becameTrueCount = 0;
                state.becameFalseCount = 0;
                state.repeatCount = 0;
            }

            // Clear loss state only after the frame has been published.
            impl_->pendingDroppedEvents = 0;
            impl_->pendingDroppedObservations = 0;
            impl_->pendingDiscontinuity = false;

            logicalControlPublication.published = true;

            // Return metadata for the published frame.
            return Types::CaptureResult::success({
                .captureSequence = destination.sequence(),
                .droppedEvents = destination.droppedEvents(),
                .droppedObservations = destination.droppedObservations(),
                .discontinuity = destination.discontinuity(),
            });
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::OutOfMemory));
        }
        catch(const std::length_error &)
        {
            return Internal::failedResult<Types::CaptureInfo>(status(StatusCode::SizeLimitExceeded));
        }
    }

    /// ------------------------------------------------------------
    /// Descriptor and health queries
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::span<const Types::DeviceInfo>> System::devices() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::DeviceInfo>>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::DeviceInfo>>(ownerStatus);
        }

        try
        {
            return GameWIP::Status::Types::Result<std::span<const Types::DeviceInfo>>::success(impl_->publicDevices());
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<std::span<const Types::DeviceInfo>>(status(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<const Types::DeviceInfo *> System::findDevice(Types::DeviceId id) const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<const Types::DeviceInfo *>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<const Types::DeviceInfo *>(ownerStatus);
        }

        if(!id.isValid())
        {
            return Internal::failedResult<const Types::DeviceInfo *>(status(StatusCode::InvalidArgument));
        }

        const std::size_t index = impl_->findDeviceIndex(id);
        if(index == impl_->devices.size() || impl_->devices[index].id != id)
        {
            return Internal::failedResult<const Types::DeviceInfo *>(status(StatusCode::NotFound));
        }

        try
        {
            const std::vector<Types::DeviceInfo> &devices = impl_->publicDevices();
            return GameWIP::Status::Types::Result<const Types::DeviceInfo *>::success(&devices[index]);
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<const Types::DeviceInfo *>(status(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<const Types::ElementInfo *> System::findElement(Types::ElementId id) const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<const Types::ElementInfo *>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<const Types::ElementInfo *>(ownerStatus);
        }

        if(!id.isValid())
        {
            return Internal::failedResult<const Types::ElementInfo *>(status(StatusCode::InvalidArgument));
        }

        id = impl_->resolveElementId(id);
        id.device = impl_->resolveDeviceId(id.device);
        const std::size_t deviceIndex = impl_->findDeviceIndex(id.device);
        if(deviceIndex == impl_->devices.size())
        {
            return Internal::failedResult<const Types::ElementInfo *>(status(StatusCode::NotFound));
        }

        try
        {
            const std::vector<Types::DeviceInfo> &devices = impl_->publicDevices();
            const auto &elements = devices[deviceIndex].elements;
            const auto element = std::find_if(
                elements.begin(),
                elements.end(),
                [id](const Types::ElementInfo &candidate)
                {
                    return candidate.id == id;
                });
            if(element == elements.end())
            {
                return Internal::failedResult<const Types::ElementInfo *>(status(StatusCode::NotFound));
            }
            return GameWIP::Status::Types::Result<const Types::ElementInfo *>::success(&*element);
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<const Types::ElementInfo *>(status(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<Types::Health> System::health() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<Types::Health>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<Types::Health>(ownerStatus);
        }

        return GameWIP::Status::Types::Result<Types::Health>::success(impl_->health);
    }

    GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> System::backends() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::vector<Types::BackendInfo>>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::vector<Types::BackendInfo>>(ownerStatus);
        }

        try
        {
            return GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>>::success(impl_->backendStatuses);
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<std::vector<Types::BackendInfo>>(status(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<std::span<const Types::BackendFailureInfo>> System::backendFailures() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::BackendFailureInfo>>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::BackendFailureInfo>>(ownerStatus);
        }

        return GameWIP::Status::Types::Result<std::span<const Types::BackendFailureInfo>>::success(impl_->backendFailureDetails);
    }

    GameWIP::Status::Types::Result<std::span<const Types::DecoderFailureInfo>> System::decoderFailures() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::DecoderFailureInfo>>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::DecoderFailureInfo>>(ownerStatus);
        }

        std::span<const Types::DecoderFailureInfo> failures{};
        if(impl_->decoders != nullptr)
        {
            failures = impl_->decoders->failures();
        }
        return GameWIP::Status::Types::Result<std::span<const Types::DecoderFailureInfo>>::success(failures);
    }

    GameWIP::Status::Types::Result<std::string_view> System::decoderName(Types::DecoderId id) const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::string_view>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::string_view>(ownerStatus);
        }

        if(!id.isValid())
        {
            return Internal::failedResult<std::string_view>(status(StatusCode::InvalidArgument));
        }

        const std::string_view name = impl_->decoders == nullptr ? std::string_view{} : impl_->decoders->decoderName(id);
        if(name.empty())
        {
            return Internal::failedResult<std::string_view>(status(StatusCode::NotFound));
        }

        return GameWIP::Status::Types::Result<std::string_view>::success(name);
    }

    GameWIP::Status::Types::Result<std::span<const Types::InvalidReportFailureInfo>> System::invalidReportFailures() const noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<std::span<const Types::InvalidReportFailureInfo>>(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::failedResult<std::span<const Types::InvalidReportFailureInfo>>(ownerStatus);
        }

        return GameWIP::Status::Types::Result<std::span<const Types::InvalidReportFailureInfo>>::success(impl_->invalidReportFailures);
    }

    GameWIP::Status::Types::Result<Types::DeviceInfo> System::copyDeviceInfo(Types::DeviceId id) const noexcept
    {
        const auto sourceResult = findDevice(id);
        if(!sourceResult.ok())
        {
            return Internal::failedResult<Types::DeviceInfo>(sourceResult.status());
        }

        try
        {
            return GameWIP::Status::Types::Result<Types::DeviceInfo>::success(*sourceResult.value());
        }
        catch(const std::bad_alloc &)
        {
            return Internal::failedResult<Types::DeviceInfo>(status(StatusCode::OutOfMemory));
        }
    }

    /// ------------------------------------------------------------
    /// Text capture configuration
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> System::setTextEnabled(bool enabled) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::result(ownerStatus);
        }

        if(!enabled)
        {
            impl_->textEnabled = false;
            return GameWIP::Status::Types::Result<void>::success();
        }

        try
        {
            impl_->pendingTextUtf8.reserve(impl_->configuration.maximumPendingTextBytes);
            impl_->textEnabled = true;
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return Internal::result(status(StatusCode::OutOfMemory));
        }
    }

    GameWIP::Status::Types::Result<void> System::setMaximumPendingTextBytes(std::size_t maximumBytes) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(status(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = requireOpenOwner(*impl_);
        if(!ownerStatus.ok())
        {
            return Internal::result(ownerStatus);
        }

        if(maximumBytes == 0)
        {
            return Internal::result(status(StatusCode::InvalidArgument));
        }

        if(impl_->pendingTextUtf8.size() > maximumBytes)
        {
            return Internal::result(status(StatusCode::SizeLimitExceeded));
        }

        try
        {
            if(impl_->textEnabled)
            {
                impl_->pendingTextUtf8.reserve(maximumBytes);
            }
            impl_->configuration.maximumPendingTextBytes = maximumBytes;
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return Internal::result(status(StatusCode::OutOfMemory));
        }
    }
} // namespace GameWIP::Input
