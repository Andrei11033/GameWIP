/// @file event_queue.cpp
/// @brief Queues source and decoder events for the next Input frame.

#include "input/internal/system_state.h"
#include "input/internal/control_identity.h"
#include "input/internal/value.h"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <utility>

namespace GameWIP::Input
{
    /// ------------------------------------------------------------
    /// Event queue and descriptor lookup
    /// ------------------------------------------------------------

    void Internal::SystemState::appendEvent(Types::Event event) noexcept
    {
        if(event.kind == Types::EventKind::DeviceConnected || event.kind == Types::EventKind::DeviceDisconnected ||
           event.kind == Types::EventKind::DeviceChanged)
        {
            event.surface = {};
        }
        else if(!event.surface.isValid())
        {
            event.surface = activeSurface;
        }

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
                        .surface = event.surface,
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
        try
        {
            pendingEvents.push_back(std::move(event));
            if(hasControlObservation)
            {
                try
                {
                    pendingControlObservations.push_back(controlObservation);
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

} // namespace GameWIP::Input
