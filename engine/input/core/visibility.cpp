/// @file visibility.cpp
/// @brief Applies decoder-owned control visibility to Input state.
#include "input/internal/system_state.h"
#include "input/internal/value.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace GameWIP::Input
{
    /// ------------------------------------------------------------
    /// Decoder-owned element visibility
    /// ------------------------------------------------------------

    bool Internal::SystemState::isElementSuppressed(Types::ElementId id) const noexcept
    {
        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);
        const std::size_t stateIndex = findStateIndex(id);
        return stateIndex < elementSuppressionCounts.size() && elementSuppressionCounts[stateIndex] != 0;
    }

    GameWIP::Status::Types::Status Internal::SystemState::suppressElement(Types::ElementId id) noexcept
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);
        const std::size_t stateIndex = findStateIndex(id);
        if(stateIndex == states.size())
        {
            return Status(StatusCode::NotFound);
        }
        if(stateIndex >= elementSuppressionCounts.size())
        {
            return Status(StatusCode::InvalidData);
        }

        std::uint32_t &count = elementSuppressionCounts[stateIndex];
        if(count == std::numeric_limits<std::uint32_t>::max())
        {
            return Status(StatusCode::SizeLimitExceeded);
        }

        if(count++ != 0)
        {
            return {};
        }

        ++suppressedElementCount;
        states[stateIndex].value = Internal::zeroValue(Internal::valueKind(states[stateIndex].value));
        states[stateIndex].validity = Types::ValueValidity::Unknown;
        states[stateIndex].becameTrueCount = 0;
        states[stateIndex].becameFalseCount = 0;
        states[stateIndex].repeatCount = 0;
        states[stateIndex].lastObservation = {};

        const auto isElementEvent = [this, id](const Types::Event &event)
        {
            const Types::ElementEvent *element = std::get_if<Types::ElementEvent>(&event.data);
            if(element == nullptr)
            {
                return false;
            }

            Types::ElementId eventId = resolveElementId(element->id);
            eventId.device = resolveDeviceId(eventId.device);
            return eventId == id;
        };
        pendingEvents.erase(std::remove_if(pendingEvents.begin(), pendingEvents.end(), isElementEvent), pendingEvents.end());
        pendingCoalescedValueEvents.erase(
            std::remove_if(pendingCoalescedValueEvents.begin(), pendingCoalescedValueEvents.end(), isElementEvent),
            pendingCoalescedValueEvents.end());
        rebuildCoalescedValueEventIndex();

        const auto isElementObservation = [this, id](const Internal::PendingControlObservation &observation)
        {
            Types::ElementId observationId = resolveElementId(observation.element);
            observationId.device = resolveDeviceId(observationId.device);
            return observationId == id;
        };
        pendingControlObservations.erase(
            std::remove_if(pendingControlObservations.begin(), pendingControlObservations.end(), isElementObservation),
            pendingControlObservations.end());

        const auto [deviceIndex, elementIndex] = findElementIndex(id);
        (void)elementIndex;
        if(deviceIndex != devices.size())
        {
            Types::DeviceInfo &device = devices[deviceIndex];
            const std::uint64_t revision = ++deviceRevision;
            device.descriptorRevision = revision;
            appendEvent({
                .kind = Types::EventKind::DeviceChanged,
                .cause = Types::EventCause::SourceChanged,
                .data = Types::DeviceEvent{device.id, revision},
            });
        }

        return {};
    }

    GameWIP::Status::Types::Status Internal::SystemState::restoreElement(Types::ElementId id) noexcept
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);
        const std::size_t stateIndex = findStateIndex(id);
        if(stateIndex == states.size())
        {
            return Status(StatusCode::NotFound);
        }
        if(stateIndex >= elementSuppressionCounts.size())
        {
            return Status(StatusCode::InvalidData);
        }

        std::uint32_t &count = elementSuppressionCounts[stateIndex];
        if(count == 0)
        {
            return {};
        }
        if(--count != 0)
        {
            return {};
        }

        --suppressedElementCount;
        states[stateIndex].becameTrueCount = 0;
        states[stateIndex].becameFalseCount = 0;
        states[stateIndex].repeatCount = 0;
        const auto [deviceIndex, elementIndex] = findElementIndex(id);
        (void)elementIndex;
        if(deviceIndex != devices.size())
        {
            Types::DeviceInfo &device = devices[deviceIndex];
            const std::uint64_t revision = ++deviceRevision;
            device.descriptorRevision = revision;
            appendEvent({
                .kind = Types::EventKind::DeviceChanged,
                .cause = Types::EventCause::SourceChanged,
                .data = Types::DeviceEvent{device.id, revision},
            });
        }

        return {};
    }

    void Internal::SystemState::mergeElementSuppressions(Types::ElementId source, Types::ElementId destination) noexcept
    {
        destination = resolveElementId(destination);
        destination.device = resolveDeviceId(destination.device);
        const std::size_t sourceIndex = source.slot == 0 ? states.size() : static_cast<std::size_t>(source.slot - 1);
        const std::size_t destinationIndex = destination.slot == 0 ? states.size() : static_cast<std::size_t>(destination.slot - 1);
        if(sourceIndex >= states.size() || destinationIndex >= states.size() || sourceIndex == destinationIndex ||
           sourceIndex >= elementSuppressionCounts.size() || destinationIndex >= elementSuppressionCounts.size())
        {
            return;
        }

        const std::uint32_t sourceCount = elementSuppressionCounts[sourceIndex];
        if(sourceCount == 0)
        {
            return;
        }

        std::uint32_t &destinationCount = elementSuppressionCounts[destinationIndex];
        if(destinationCount == 0)
        {
            states[destinationIndex].value = Internal::zeroValue(Internal::valueKind(states[destinationIndex].value));
            states[destinationIndex].validity = Types::ValueValidity::Unknown;
            states[destinationIndex].becameTrueCount = 0;
            states[destinationIndex].becameFalseCount = 0;
            states[destinationIndex].repeatCount = 0;
            states[destinationIndex].lastObservation = {};

            const auto isDestinationEvent = [this, destination](const Types::Event &event)
            {
                const Types::ElementEvent *element = std::get_if<Types::ElementEvent>(&event.data);
                if(element == nullptr)
                {
                    return false;
                }

                Types::ElementId eventId = resolveElementId(element->id);
                eventId.device = resolveDeviceId(eventId.device);
                return eventId == destination;
            };
            pendingEvents.erase(std::remove_if(pendingEvents.begin(), pendingEvents.end(), isDestinationEvent), pendingEvents.end());
            pendingCoalescedValueEvents.erase(
                std::remove_if(pendingCoalescedValueEvents.begin(), pendingCoalescedValueEvents.end(), isDestinationEvent),
                pendingCoalescedValueEvents.end());
            rebuildCoalescedValueEventIndex();

            const auto isDestinationObservation = [this, destination](const Internal::PendingControlObservation &observation)
            {
                Types::ElementId observationId = resolveElementId(observation.element);
                observationId.device = resolveDeviceId(observationId.device);
                return observationId == destination;
            };
            pendingControlObservations.erase(
                std::remove_if(pendingControlObservations.begin(), pendingControlObservations.end(), isDestinationObservation),
                pendingControlObservations.end());
        }
        else if(suppressedElementCount != 0)
        {
            --suppressedElementCount;
        }

        destinationCount += sourceCount;
        elementSuppressionCounts[sourceIndex] = 0;
    }

    void Internal::SystemState::clearElementSuppressions(Types::ElementId id) noexcept
    {
        id = resolveElementId(id);
        id.device = resolveDeviceId(id.device);
        const std::size_t stateIndex = findStateIndex(id);
        if(stateIndex >= elementSuppressionCounts.size())
        {
            return;
        }

        if(elementSuppressionCounts[stateIndex] != 0)
        {
            --suppressedElementCount;
            elementSuppressionCounts[stateIndex] = 0;
        }
    }

    const std::vector<Types::DeviceInfo> &Internal::SystemState::publicDevices()
    {
        if(suppressedElementCount == 0)
        {
            return devices;
        }
        if(exposedDevicesValid && exposedDevicesRevision == deviceRevision)
        {
            return exposedDevices;
        }

        exposedDevices.clear();
        exposedDevices.reserve(devices.size());
        for(const Types::DeviceInfo &device : devices)
        {
            Types::DeviceInfo exposed = device;
            exposed.elements.erase(
                std::remove_if(
                    exposed.elements.begin(),
                    exposed.elements.end(),
                    [this](const Types::ElementInfo &element)
                    {
                        return isElementSuppressed(element.id);
                    }),
                exposed.elements.end());
            exposedDevices.push_back(std::move(exposed));
        }

        exposedDevicesRevision = deviceRevision;
        exposedDevicesValid = true;
        return exposedDevices;
    }

    void Internal::SystemState::appendElementState(Types::ElementState state)
    {
        states.push_back(state);
        try
        {
            elementSuppressionCounts.push_back(0);
        }
        catch(...)
        {
            states.pop_back();
            throw;
        }
    }
} // namespace GameWIP::Input
