/// @file events.cpp
/// @brief Builds logical control transitions from backend observations.

#include "input/internal/system_state.h"
#include "input/internal/control_identity.h"
#include "input/internal/helpers/backend_writer_helpers.h"
#include "input/internal/value.h"

#include <algorithm>
#include <limits>
#include <new>
#include <stdexcept>
#include <tuple>
#include <variant>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] bool aggregateable(const Types::ElementInfo &element) noexcept
        {
            return aggregateControlIdentity(element).has_value() && element.kind == Types::ValueKind::Boolean &&
                   element.reporting == Types::ReportingMode::Absolute;
        }

        [[nodiscard]] auto groupKey(const LogicalControlGroup &group) noexcept
        {
            return logicalControlKey(group.device, group.identity);
        }

        [[nodiscard]] auto valueGroupKey(const LogicalValueGroup &group) noexcept
        {
            return logicalValueKey(group.device, group.identity, group.reporting);
        }

        [[nodiscard]] auto valueCandidateKey(const LogicalValueCandidate &candidate) noexcept
        {
            return logicalValueKey(candidate.device, candidate.identity, candidate.reporting);
        }

        [[nodiscard]] bool numericElement(const Types::ElementInfo &element) noexcept
        {
            return element.kind != Types::ValueKind::None && element.kind != Types::ValueKind::Boolean && Internal::componentCount(element.kind) != 0;
        }

        [[nodiscard]] bool sourceActiveForElement(
            const SystemState &state,
            const Types::DeviceInfo &device,
            const Types::ElementInfo &element) noexcept
        {
            for(std::size_t sourceIndex = 0; sourceIndex < device.sources.size(); ++sourceIndex)
            {
                const Types::SourceInfo &source = device.sources[sourceIndex];
                if(source.active && source.backend == element.authoritativeBackend &&
                   Internal::Helpers::belongsToSource(state, device, element, sourceIndex))
                {
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] Types::Value logicalValueForElement(const SystemState &state, const Types::Value &value, Types::ElementId id) noexcept
        {
            const Types::ElementInfo *element = state.findElement(id);
            return element == nullptr ? value : Internal::logicalValue(value, *element);
        }

        [[nodiscard]] bool sameLogicalValue(
            const SystemState &state,
            const LogicalValueGroup &group,
            Types::ReportingMode reporting,
            const Types::Value &value,
            Types::ElementId element) noexcept
        {
            if(!group.valueKnown || !group.selectedElement.isValid() || group.reporting != reporting)
            {
                return false;
            }

            return logicalValueForElement(state, group.value, group.selectedElement) == logicalValueForElement(state, value, element);
        }

        [[nodiscard]] auto observationKey(const PendingControlObservation &observation, Types::DeviceId device) noexcept
        {
            return logicalControlKey(device, observation.identity);
        }

        [[nodiscard]] auto elementKey(const Types::ElementInfo &element, Types::DeviceId device) noexcept
        {
            const std::optional<Types::ControlIdentity> identity = aggregateControlIdentity(element);
            return logicalControlKey(device, identity.value_or(Types::ControlIdentity{}));
        }

    } // namespace

    GameWIP::Status::Types::Status Internal::SystemState::rebuildLogicalControlGroups() noexcept
    {
        logicalControlGroups.clear();

        try
        {
            std::size_t aggregateableElementCount = 0;
            for(const Types::DeviceInfo &device : devices)
            {
                for(const Types::ElementInfo &element : device.elements)
                {
                    if(aggregateable(element) && !isElementSuppressed(element.id))
                    {
                        ++aggregateableElementCount;
                    }
                }
            }

            const std::size_t maximumGroupCount = logicalControlGroups.max_size();
            if(aggregateableElementCount > maximumGroupCount || pendingControlObservations.size() > maximumGroupCount - aggregateableElementCount)
            {
                return Status(StatusCode::SizeLimitExceeded);
            }
            logicalControlGroups.reserve(aggregateableElementCount + pendingControlObservations.size());

            // Index current controls and controls removed during this interval.
            for(const Types::DeviceInfo &device : devices)
            {
                const Types::DeviceId logicalDevice = resolveDeviceId(device.id);
                for(const Types::ElementInfo &element : device.elements)
                {
                    const std::optional<Types::ControlIdentity> identity = aggregateControlIdentity(element);
                    if(!identity.has_value() || element.kind != Types::ValueKind::Boolean || element.reporting != Types::ReportingMode::Absolute ||
                       isElementSuppressed(element.id))
                    {
                        continue;
                    }

                    logicalControlGroups.push_back({
                        .device = logicalDevice,
                        .identity = *identity,
                        .currentlyPresent = true,
                    });
                }
            }
            for(const PendingControlObservation &observation : pendingControlObservations)
            {
                if(isElementSuppressed(observation.element))
                {
                    continue;
                }

                logicalControlGroups.push_back({
                    .device = resolveDeviceId(observation.device),
                    .identity = observation.identity,
                });
            }

            std::sort(
                logicalControlGroups.begin(),
                logicalControlGroups.end(),
                [](const LogicalControlGroup &left, const LogicalControlGroup &right)
                {
                    return groupKey(left) < groupKey(right);
                });

            // Merge duplicate keys while preserving whether a descriptor remains.
            std::size_t uniqueCount = 0;
            for(std::size_t index = 0; index < logicalControlGroups.size(); ++index)
            {
                const LogicalControlGroup &candidate = logicalControlGroups[index];
                if(uniqueCount != 0 && groupKey(logicalControlGroups[uniqueCount - 1]) == groupKey(candidate))
                {
                    logicalControlGroups[uniqueCount - 1].currentlyPresent |= candidate.currentlyPresent;
                    continue;
                }

                if(uniqueCount != index)
                {
                    logicalControlGroups[uniqueCount] = candidate;
                }
                ++uniqueCount;
            }
            logicalControlGroups.resize(uniqueCount);

            // Count current known and active sources for each logical control.
            for(std::size_t groupStart = 0; groupStart < logicalControlGroups.size();)
            {
                const Types::DeviceId deviceId = logicalControlGroups[groupStart].device;
                std::size_t groupEnd = groupStart + 1;
                while(groupEnd < logicalControlGroups.size() && logicalControlGroups[groupEnd].device == deviceId)
                {
                    ++groupEnd;
                }

                const std::size_t deviceIndex = findDeviceIndex(deviceId);
                if(deviceIndex != devices.size())
                {
                    for(const Types::ElementInfo &element : devices[deviceIndex].elements)
                    {
                        if(!aggregateable(element) || isElementSuppressed(element.id))
                        {
                            continue;
                        }

                        const auto group = std::lower_bound(
                            logicalControlGroups.begin() + static_cast<std::ptrdiff_t>(groupStart),
                            logicalControlGroups.begin() + static_cast<std::ptrdiff_t>(groupEnd),
                            elementKey(element, deviceId),
                            [](const LogicalControlGroup &candidate, const auto &key)
                            {
                                return groupKey(candidate) < key;
                            });
                        if(group == logicalControlGroups.begin() + static_cast<std::ptrdiff_t>(groupEnd) ||
                           groupKey(*group) != elementKey(element, deviceId))
                        {
                            continue;
                        }

                        const std::size_t stateIndex = findStateIndex(element.id);
                        if(stateIndex == states.size() || states[stateIndex].validity != Types::ValueValidity::Valid)
                        {
                            continue;
                        }

                        ++group->knownSources;

                        const bool *active = std::get_if<bool>(&states[stateIndex].value);
                        if(active != nullptr && *active)
                        {
                            ++group->activeSources;
                            group->surface = states[stateIndex].surface;
                        }
                    }
                }

                groupStart = groupEnd;
            }

            logicalControlGroupsRevision = deviceRevision;
            logicalControlGroupsDirty = false;
            return {};
        }
        catch(const std::bad_alloc &)
        {
            logicalControlGroupsDirty = true;
            return Status(StatusCode::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Status Internal::SystemState::prepareLogicalControlEvents() noexcept
    {
        pendingControlEvents.clear();

        if(logicalControlGroupsRevision != deviceRevision)
        {
            logicalControlGroupsDirty = true;
        }

        // A missing cached key means descriptor revisions did not cover a control change.
        if(!logicalControlGroupsDirty)
        {
            for(const PendingControlObservation &observation : pendingControlObservations)
            {
                if(isElementSuppressed(observation.element))
                {
                    continue;
                }

                const Types::DeviceId logicalDevice = resolveDeviceId(observation.device);
                const auto group = std::lower_bound(
                    logicalControlGroups.begin(),
                    logicalControlGroups.end(),
                    observationKey(observation, logicalDevice),
                    [](const LogicalControlGroup &candidate, const auto &key)
                    {
                        return groupKey(candidate) < key;
                    });
                if(group == logicalControlGroups.end() || groupKey(*group) != observationKey(observation, logicalDevice))
                {
                    logicalControlGroupsDirty = true;
                    break;
                }
            }
        }

        // Lost source transitions cannot produce reliable logical edges; resync from current states.
        if(pendingControlAggregationIncomplete)
        {
            logicalControlGroupsDirty = true;
        }
        bool groupsRebuilt = false;
        if(logicalControlGroupsDirty)
        {
            const Status rebuildStatus = rebuildLogicalControlGroups();
            if(!rebuildStatus.ok())
            {
                return rebuildStatus;
            }
            groupsRebuilt = true;
        }

        try
        {
            pendingControlEvents.reserve(pendingControlObservations.size());

            if(pendingControlAggregationIncomplete)
            {
                return {};
            }

            // A valid cache represents the previous captured frame. Apply this
            // interval's source deltas before rewinding to its starting state.
            if(!groupsRebuilt)
            {
                for(const PendingControlObservation &observation : pendingControlObservations)
                {
                    if(isElementSuppressed(observation.element))
                    {
                        continue;
                    }

                    const Types::DeviceId logicalDevice = resolveDeviceId(observation.device);
                    const auto group = std::lower_bound(
                        logicalControlGroups.begin(),
                        logicalControlGroups.end(),
                        observationKey(observation, logicalDevice),
                        [](const LogicalControlGroup &candidate, const auto &key)
                        {
                            return groupKey(candidate) < key;
                        });
                    if(group == logicalControlGroups.end() || groupKey(*group) != observationKey(observation, logicalDevice))
                    {
                        continue;
                    }

                    if(observation.currentKnown && observation.currentActive)
                    {
                        if(!observation.previousKnown || !observation.previousActive)
                        {
                            ++group->activeSources;
                        }
                    }
                    else if(observation.previousKnown && observation.previousActive && group->activeSources != 0)
                    {
                        --group->activeSources;
                    }

                    if(!observation.previousKnown && observation.currentKnown)
                    {
                        ++group->knownSources;
                    }
                    else if(observation.previousKnown && !observation.currentKnown && group->knownSources != 0)
                    {
                        --group->knownSources;
                    }
                }
            }

            // Rewind source changes to find each logical control's interval baseline.
            for(auto observation = pendingControlObservations.rbegin(); observation != pendingControlObservations.rend(); ++observation)
            {
                if(isElementSuppressed(observation->element))
                {
                    continue;
                }

                const Types::DeviceId logicalDevice = resolveDeviceId(observation->device);
                const auto group = std::lower_bound(
                    logicalControlGroups.begin(),
                    logicalControlGroups.end(),
                    observationKey(*observation, logicalDevice),
                    [](const LogicalControlGroup &candidate, const auto &key)
                    {
                        return groupKey(candidate) < key;
                    });
                if(group == logicalControlGroups.end() || groupKey(*group) != observationKey(*observation, logicalDevice))
                {
                    continue;
                }

                if(observation->currentKnown && observation->currentActive && group->activeSources != 0)
                {
                    --group->activeSources;
                }
                if(observation->previousKnown && observation->previousActive)
                {
                    ++group->activeSources;
                }
                if(observation->currentKnown && !observation->previousKnown && group->knownSources != 0)
                {
                    --group->knownSources;
                }
                else if(observation->previousKnown && !observation->currentKnown)
                {
                    ++group->knownSources;
                }
            }

            // Replay observations and emit only aggregate state edges.
            for(const PendingControlObservation &observation : pendingControlObservations)
            {
                if(isElementSuppressed(observation.element))
                {
                    continue;
                }

                const Types::DeviceId logicalDevice = resolveDeviceId(observation.device);
                const auto group = std::lower_bound(
                    logicalControlGroups.begin(),
                    logicalControlGroups.end(),
                    observationKey(observation, logicalDevice),
                    [](const LogicalControlGroup &candidate, const auto &key)
                    {
                        return groupKey(candidate) < key;
                    });
                if(group == logicalControlGroups.end() || groupKey(*group) != observationKey(observation, logicalDevice))
                {
                    continue;
                }

                const bool wasActive = group->activeSources != 0;
                const bool wasKnown = group->knownSources != 0;
                group->surface = observation.surface;
                if(observation.previousKnown && observation.previousActive && group->activeSources != 0)
                {
                    --group->activeSources;
                }
                if(observation.currentKnown && observation.currentActive)
                {
                    ++group->activeSources;
                }
                if(observation.previousKnown && !observation.currentKnown && group->knownSources != 0)
                {
                    --group->knownSources;
                }
                else if(!observation.previousKnown && observation.currentKnown)
                {
                    ++group->knownSources;
                }

                const bool isActive = group->activeSources != 0;
                const bool isKnown = group->knownSources != 0;
                if(wasKnown && !isKnown)
                {
                    pendingControlEvents.push_back({
                        .sequence = observation.sequence,
                        .timestamp = observation.timestamp,
                        .kind = Types::EventKind::ControlInvalidated,
                        .cause = observation.cause,
                        .data =
                            Types::ControlEvent{
                                .device = logicalDevice,
                                .identity = observation.identity,
                                .previousActive = wasActive,
                                .active = isActive,
                                .previousKnown = wasKnown,
                            },
                        .surface = observation.surface,
                    });
                    continue;
                }

                if(wasActive == isActive)
                {
                    continue;
                }

                pendingControlEvents.push_back({
                    .sequence = observation.sequence,
                    .timestamp = observation.timestamp,
                    .kind = Types::EventKind::ControlChanged,
                    .cause = observation.cause,
                    .data =
                        Types::ControlEvent{
                            .device = logicalDevice,
                            .identity = observation.identity,
                            .previousActive = wasActive,
                            .active = isActive,
                            .previousKnown = wasKnown,
                        },
                    .surface = observation.surface,
                });
            }

            return {};
        }
        catch(const std::bad_alloc &)
        {
            logicalControlGroupsDirty = true;
            return Status(StatusCode::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Status Internal::SystemState::rebuildLogicalValueGroups() noexcept
    {
        try
        {
            std::vector<LogicalValueCandidate> replacementCandidates{};
            std::vector<LogicalValueGroup> replacementGroups{};
            std::vector<std::size_t> replacementElementLookup(states.size(), std::numeric_limits<std::size_t>::max());

            std::size_t candidateCount = 0;
            for(const Types::DeviceInfo &device : devices)
            {
                candidateCount += static_cast<std::size_t>(std::count_if(
                    device.elements.begin(),
                    device.elements.end(),
                    [this](const Types::ElementInfo &element)
                    {
                        return numericElement(element) && aggregateControlIdentity(element).has_value() && !isElementSuppressed(element.id);
                    }));
            }
            replacementCandidates.reserve(candidateCount);
            replacementGroups.reserve(candidateCount);

            for(const Types::DeviceInfo &device : devices)
            {
                const Types::DeviceId logicalDevice = resolveDeviceId(device.id);
                for(const Types::ElementInfo &element : device.elements)
                {
                    const std::optional<Types::ControlIdentity> identity = aggregateControlIdentity(element);
                    if(!numericElement(element) || !identity.has_value() || isElementSuppressed(element.id))
                    {
                        continue;
                    }

                    const BackendPriorityRegistration priority = backendPriority(*this, element.authoritativeBackend);
                    replacementCandidates.push_back({
                        .element = element.id,
                        .device = logicalDevice,
                        .identity = *identity,
                        .kind = element.kind,
                        .reporting = element.reporting,
                        .priority = priority.priorities.controlValue,
                        .backendOrder = priority.registrationOrder,
                    });
                }
            }

            std::sort(
                replacementCandidates.begin(),
                replacementCandidates.end(),
                [](const LogicalValueCandidate &left, const LogicalValueCandidate &right)
                {
                    const auto leftKey = valueCandidateKey(left);
                    const auto rightKey = valueCandidateKey(right);
                    if(leftKey != rightKey)
                    {
                        return leftKey < rightKey;
                    }
                    if(left.priority != right.priority)
                    {
                        return left.priority > right.priority;
                    }
                    if(left.backendOrder != right.backendOrder)
                    {
                        return left.backendOrder < right.backendOrder;
                    }
                    return left.element.slot < right.element.slot;
                });

            for(std::size_t candidateIndex = 0; candidateIndex < replacementCandidates.size(); ++candidateIndex)
            {
                LogicalValueCandidate &candidate = replacementCandidates[candidateIndex];
                if(replacementGroups.empty() || valueGroupKey(replacementGroups.back()) != valueCandidateKey(candidate))
                {
                    replacementGroups.push_back({
                        .device = candidate.device,
                        .identity = candidate.identity,
                        .kind = candidate.kind,
                        .reporting = candidate.reporting,
                    });

                    const auto previous = std::lower_bound(
                        logicalValueGroups.begin(),
                        logicalValueGroups.end(),
                        valueGroupKey(replacementGroups.back()),
                        [](const LogicalValueGroup &current, const auto &key)
                        {
                            return valueGroupKey(current) < key;
                        });
                    if(previous != logicalValueGroups.end() && valueGroupKey(*previous) == valueGroupKey(replacementGroups.back()))
                    {
                        replacementGroups.back().selectedElement = previous->selectedElement;
                        replacementGroups.back().value = previous->value;
                        replacementGroups.back().valueKnown = previous->valueKnown;
                        replacementGroups.back().kind = previous->kind;
                        replacementGroups.back().reporting = previous->reporting;
                    }
                }

                candidate.groupIndex = replacementGroups.size() - 1;
                if(candidate.element.slot != 0)
                {
                    const std::size_t slotIndex = static_cast<std::size_t>(candidate.element.slot - 1U);
                    if(slotIndex < replacementElementLookup.size())
                    {
                        replacementElementLookup[slotIndex] = candidate.groupIndex;
                    }
                }
            }

            logicalValueGroups.swap(replacementGroups);
            logicalValueCandidates.swap(replacementCandidates);
            logicalValueGroupByElementSlot.swap(replacementElementLookup);
            logicalValueGroupsRevision = deviceRevision;
            logicalValueGroupsDirty = false;
            return {};
        }
        catch(const std::bad_alloc &)
        {
            logicalValueGroupsDirty = true;
            return Status(StatusCode::OutOfMemory);
        }
        catch(const std::length_error &)
        {
            logicalValueGroupsDirty = true;
            return Status(StatusCode::SizeLimitExceeded);
        }
    }

    GameWIP::Status::Types::Status Internal::SystemState::prepareLogicalValueEvents() noexcept
    {
        if(logicalValueGroupsRevision != deviceRevision)
        {
            logicalValueGroupsDirty = true;
        }
        if(logicalValueGroupsDirty)
        {
            const Status rebuildStatus = rebuildLogicalValueGroups();
            if(!rebuildStatus.ok())
            {
                return rebuildStatus;
            }
        }

        try
        {
            pendingValueEvents.clear();
            pendingValueEvents.reserve(logicalValueGroups.size());
            for(LogicalValueGroup &group : logicalValueGroups)
            {
                group.latestEventSequence = 0;
                group.latestEventTimestamp = {};
                group.latestEventCause = Types::EventCause::Reported;
                group.observedThisInterval = false;
                group.invalidatedThisInterval = false;
                group.currentValue = {};
                group.currentSelectedElement = {};
                group.currentKind = Types::ValueKind::None;
                group.currentReporting = Types::ReportingMode::Absolute;
                group.currentValidity = group.valueKnown ? Types::ValueValidity::Unavailable : Types::ValueValidity::Unknown;

                const auto first = std::lower_bound(
                    logicalValueCandidates.begin(),
                    logicalValueCandidates.end(),
                    valueGroupKey(group),
                    [](const LogicalValueCandidate &candidate, const auto &key)
                    {
                        return valueCandidateKey(candidate) < key;
                    });
                for(auto candidate = first; candidate != logicalValueCandidates.end() && valueCandidateKey(*candidate) == valueGroupKey(group);
                    ++candidate)
                {
                    const Types::ElementInfo *element = findElement(candidate->element);
                    const std::size_t stateIndex = findStateIndex(candidate->element);
                    const std::size_t deviceIndex = findDeviceIndex(candidate->device);
                    if(element == nullptr || stateIndex == states.size() || deviceIndex == devices.size() ||
                       !sourceActiveForElement(*this, devices[deviceIndex], *element) || states[stateIndex].validity != Types::ValueValidity::Valid)
                    {
                        continue;
                    }

                    group.currentSelectedElement = element->id;
                    group.surface = states[stateIndex].surface;
                    group.currentKind = element->kind;
                    group.currentReporting = element->reporting;
                    group.currentValue = states[stateIndex].value;
                    group.currentValidity = Types::ValueValidity::Valid;
                    break;
                }
            }

            // Associate each source observation with a logical group in one pass.
            const auto associateSourceEvent = [this](const Types::Event &event)
            {
                if(event.kind != Types::EventKind::ElementChanged && event.kind != Types::EventKind::ElementRepeated &&
                   event.kind != Types::EventKind::ElementInvalidated)
                {
                    return;
                }

                const Types::ElementEvent *elementEvent = std::get_if<Types::ElementEvent>(&event.data);
                if(elementEvent == nullptr)
                {
                    return;
                }

                const Types::ElementId elementId = resolveElementId(elementEvent->id);
                if(elementId.slot == 0)
                {
                    return;
                }
                const std::size_t slotIndex = static_cast<std::size_t>(elementId.slot - 1U);
                if(slotIndex >= logicalValueGroupByElementSlot.size())
                {
                    return;
                }

                const std::size_t groupIndex = logicalValueGroupByElementSlot[slotIndex];
                if(groupIndex >= logicalValueGroups.size())
                {
                    return;
                }
                LogicalValueGroup &group = logicalValueGroups[groupIndex];
                const bool currentSelection =
                    group.currentValidity == Types::ValueValidity::Valid && resolveElementId(group.currentSelectedElement) == elementId;
                const bool previousSelectionInvalidated = event.kind == Types::EventKind::ElementInvalidated && group.valueKnown &&
                                                          group.selectedElement.isValid() && resolveElementId(group.selectedElement) == elementId;
                if(!currentSelection && !previousSelectionInvalidated)
                {
                    return;
                }

                if(event.sequence >= group.latestEventSequence)
                {
                    group.latestEventSequence = event.sequence;
                    group.latestEventTimestamp = event.timestamp;
                    group.latestEventCause = event.cause;
                    group.surface = event.surface;
                }
                group.observedThisInterval |= event.kind == Types::EventKind::ElementChanged && currentSelection;
                group.invalidatedThisInterval |= event.kind == Types::EventKind::ElementInvalidated && previousSelectionInvalidated;
            };
            for(const Types::Event &event : pendingEvents)
            {
                associateSourceEvent(event);
            }
            for(const Types::Event &event : pendingCoalescedValueEvents)
            {
                associateSourceEvent(event);
            }

            for(LogicalValueGroup &group : logicalValueGroups)
            {
                const Types::ReportingMode reporting =
                    group.currentValidity == Types::ValueValidity::Valid ? group.currentReporting : group.reporting;
                if(reporting == Types::ReportingMode::Relative)
                {
                    if(group.currentValidity == Types::ValueValidity::Valid &&
                       (group.observedThisInterval || group.currentValue != zeroValue(group.kind)))
                    {
                        pendingValueEvents.push_back({
                            .sequence = group.latestEventSequence == 0 ? nextSequence - 1U : group.latestEventSequence,
                            .timestamp = group.latestEventTimestamp.receivedAt == Types::Clock::time_point{}
                                             ? Types::Timestamp{.receivedAt = Types::Clock::now()}
                                             : group.latestEventTimestamp,
                            .kind = Types::EventKind::ControlValueChanged,
                            .cause = group.latestEventSequence == 0 ? Types::EventCause::Resynchronized : group.latestEventCause,
                            .data =
                                Types::ControlValueEvent{
                                    .device = group.device,
                                    .identity = group.identity,
                                    .kind = group.currentKind,
                                    .reporting = group.currentReporting,
                                    .value = group.currentValue,
                                    .validity = Types::ValueValidity::Valid,
                                },
                            .surface = group.surface,
                        });
                    }

                    continue;
                }

                if(group.currentValidity == Types::ValueValidity::Valid)
                {
                    const Types::Value currentLogicalValue = logicalValueForElement(*this, group.currentValue, group.currentSelectedElement);
                    const Types::Value previousLogicalValue =
                        group.valueKnown ? logicalValueForElement(*this, group.value, group.selectedElement) : Types::Value{};
                    if(group.valueKnown && !sameLogicalValue(*this, group, group.currentReporting, group.currentValue, group.currentSelectedElement))
                    {
                        const Types::EventCause cause = group.latestEventSequence != 0 ? group.latestEventCause : Types::EventCause::SourceChanged;
                        pendingValueEvents.push_back({
                            .sequence = group.latestEventSequence == 0 ? nextSequence - 1U : group.latestEventSequence,
                            .timestamp = group.latestEventTimestamp.receivedAt == Types::Clock::time_point{}
                                             ? Types::Timestamp{.receivedAt = Types::Clock::now()}
                                             : group.latestEventTimestamp,
                            .kind = Types::EventKind::ControlValueChanged,
                            .cause = cause,
                            .data =
                                Types::ControlValueEvent{
                                    .device = group.device,
                                    .identity = group.identity,
                                    .kind = valueKind(currentLogicalValue),
                                    .reporting = group.currentReporting,
                                    .value = currentLogicalValue,
                                    .previousValue = previousLogicalValue,
                                    .previousKnown = true,
                                    .validity = Types::ValueValidity::Valid,
                                },
                            .surface = group.surface,
                        });
                    }

                    continue;
                }

                if(group.valueKnown && group.invalidatedThisInterval)
                {
                    const Types::Value previousLogicalValue = logicalValueForElement(*this, group.value, group.selectedElement);
                    pendingValueEvents.push_back({
                        .sequence = group.latestEventSequence == 0 ? nextSequence - 1U : group.latestEventSequence,
                        .timestamp = group.latestEventTimestamp.receivedAt == Types::Clock::time_point{}
                                         ? Types::Timestamp{.receivedAt = Types::Clock::now()}
                                         : group.latestEventTimestamp,
                        .kind = Types::EventKind::ControlInvalidated,
                        .cause = group.latestEventSequence == 0 ? Types::EventCause::Disconnected : group.latestEventCause,
                        .data =
                            Types::ControlValueEvent{
                                .device = group.device,
                                .identity = group.identity,
                                .kind = valueKind(previousLogicalValue),
                                .reporting = group.reporting,
                                .value = previousLogicalValue,
                                .previousValue = previousLogicalValue,
                                .previousKnown = true,
                                .validity = Types::ValueValidity::Unavailable,
                            },
                        .surface = group.surface,
                    });
                }
            }

            return {};
        }
        catch(const std::bad_alloc &)
        {
            logicalValueGroupsDirty = true;
            return Status(StatusCode::OutOfMemory);
        }
    }

    void Internal::SystemState::commitLogicalValueState() noexcept
    {
        for(LogicalValueGroup &group : logicalValueGroups)
        {
            if(group.currentValidity == Types::ValueValidity::Valid)
            {
                group.kind = group.currentKind;
                group.reporting = group.currentReporting;
                group.selectedElement = group.currentSelectedElement;
                group.valueKnown = true;
                group.value = group.currentReporting == Types::ReportingMode::Relative ? zeroValue(group.currentKind) : group.currentValue;
            }
            else if(group.invalidatedThisInterval)
            {
                group.valueKnown = false;
                group.selectedElement = {};
            }
        }
    }
} // namespace GameWIP::Input::Internal
