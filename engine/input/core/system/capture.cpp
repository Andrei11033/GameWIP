/// @file capture.cpp
/// @brief Captures provider observations and publishes coherent Input frames.

#include "input/internal/system_state.h"
#include "input/internal/control_identity.h"
#include "input/internal/results.h"
#include "input/internal/provider_registry.h"
#include "input/internal/value.h"
#include "input/internal/helpers/system_operation.h"

#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>

namespace GameWIP::Input
{
    namespace
    {
        using StatusCode = GameWIP::Status::Types::Code;
        using OperationStatus = GameWIP::Status::Types::Status;
        namespace SystemHelpers = Internal::Helpers;

        template <typename T> void releaseStorage(std::vector<T> &values) noexcept
        {
            std::vector<T>{}.swap(values);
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
    /// Frame capture
    /// ------------------------------------------------------------

    Types::CaptureResult System::capture(Types::Frame &destination) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }

        const OperationStatus ownerStatus = SystemHelpers::requireOpenOwner(*impl_);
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
                        return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
                    }
                    visibleComponentCount += componentCount;
                }
            }
            if(visibleStateCount == std::numeric_limits<std::size_t>::max())
            {
                return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
            }
            const bool allStatesVisible = visibleStateCount == impl_->states.size();
            std::size_t logicalControlStateCount = 0;
            if(captureControlStates &&
               impl_->logicalControlGroups.size() > std::numeric_limits<std::size_t>::max() - impl_->logicalValueGroups.size())
            {
                return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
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
                return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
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
                return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
            }
            frameEventCapacity -= suppressedEventCount;
            if(impl_->pendingControlEvents.size() > std::numeric_limits<std::size_t>::max() - impl_->pendingValueEvents.size())
            {
                return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
            }
            const std::size_t generatedEventCount = impl_->pendingControlEvents.size() + impl_->pendingValueEvents.size();
            if(generatedEventCount > std::numeric_limits<std::size_t>::max() - frameEventCapacity)
            {
                return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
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
                releaseStorage(destination.states_);
                releaseStorage(destination.sourceEvents_);
                releaseStorage(destination.elementChanges_);
                releaseStorage(destination.componentOffsets_);
                releaseStorage(destination.componentChanges_);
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
                        .validity = group.knownSources != 0
                                        ? Types::ValueValidity::Valid
                                        : (group.currentlyPresent ? Types::ValueValidity::Unknown : Types::ValueValidity::Unavailable),
                        .surface = group.surface,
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
                        .surface = group.surface,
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
            else
            {
                releaseStorage(destination.controlStates_);
            }
            if(!captureDeviceStates)
            {
                releaseStorage(destination.deviceStates_);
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
                        : !haveEvent
                            ? impl_->pendingCoalescedValueEvents[coalescedEventIndex].sequence
                            : std::min(impl_->pendingEvents[eventIndex].sequence, impl_->pendingCoalescedValueEvents[coalescedEventIndex].sequence);
                    const std::uint64_t nextLogicalSequence =
                        !haveControlEvent
                            ? (haveValueEvent ? impl_->pendingValueEvents[valueEventIndex].sequence : std::numeric_limits<std::uint64_t>::max())
                        : !haveValueEvent
                            ? impl_->pendingControlEvents[controlEventIndex].sequence
                            : std::min(impl_->pendingControlEvents[controlEventIndex].sequence, impl_->pendingValueEvents[valueEventIndex].sequence);

                    if((haveControlEvent || haveValueEvent) && ((!haveEvent && !haveCoalescedEvent) || nextLogicalSequence <= nextSourceSequence))
                    {
                        appendNextLogicalEvent();
                        continue;
                    }

                    const bool takeCoalescedEvent =
                        haveCoalescedEvent &&
                        (!haveEvent || impl_->pendingCoalescedValueEvents[coalescedEventIndex].sequence < impl_->pendingEvents[eventIndex].sequence);
                    Types::Event &event =
                        takeCoalescedEvent ? impl_->pendingCoalescedValueEvents[coalescedEventIndex++] : impl_->pendingEvents[eventIndex++];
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
                releaseStorage(destination.rawReports_);
                releaseStorage(impl_->pendingRawReports);
            }
            if(impl_->textEnabled)
            {
                destination.textUtf8_.swap(impl_->pendingTextUtf8);
            }
            else
            {
                std::string{}.swap(destination.textUtf8_);
                std::string{}.swap(impl_->pendingTextUtf8);
            }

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
            return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::OutOfMemory));
        }
        catch(const std::length_error &)
        {
            return Internal::failedResult<Types::CaptureInfo>(SystemHelpers::makeStatus(StatusCode::SizeLimitExceeded));
        }
    }

} // namespace GameWIP::Input
