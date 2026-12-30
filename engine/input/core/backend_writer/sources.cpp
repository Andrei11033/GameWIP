/// @file sources.cpp
/// @brief Updates backend source and device lifecycle state.

#include "input/internal/backend_writer.h"
#include "input/internal/system_state.h"
#include "input/internal/helpers/backend_writer_helpers.h"

#include <algorithm>
#include <cstddef>
#include <new>
#include <utility>
#include <vector>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

    } // namespace

    void BackendWriter::recordDroppedObservations(std::uint64_t count) noexcept
    {
        if(state_ == nullptr || !state_->open || count == 0)
        {
            return;
        }

        state_->health.totalDroppedObservations += count;
        state_->pendingDroppedObservations += count;
        state_->pendingDiscontinuity = true;
    }

    void BackendWriter::markDiscontinuity() noexcept
    {
        if(state_ != nullptr && state_->open)
        {
            state_->pendingDiscontinuity = true;
        }
    }

    void BackendWriter::recordInvalidReport(StatusCode code, std::string_view context, Types::BackendKind backend, Types::DeviceId device) noexcept
    {
        if(state_ != nullptr && state_->open)
        {
            state_->recordInvalidReport(code, context, backend, device.isValid() ? std::optional<Types::DeviceId>{device} : std::nullopt);
        }
    }

    void BackendWriter::recordInvalidReport(
        const Status &status,
        std::string_view context,
        Types::BackendKind backend,
        Types::DeviceId device) noexcept
    {
        if(state_ != nullptr && state_->open)
        {
            state_->recordInvalidReport(status, context, backend, device.isValid() ? std::optional<Types::DeviceId>{device} : std::nullopt);
        }
    }

    void BackendWriter::recordBackendFailure(
        Types::BackendKind backend,
        const Status &status,
        std::string_view context,
        std::optional<Types::DeviceId> device,
        bool recoveredByFallback) noexcept
    {
        if(state_ != nullptr && state_->open)
        {
            state_->recordBackendFailure(backend, device, context, status, recoveredByFallback);
        }
    }

    Status BackendWriter::setConnected(Types::DeviceId id, bool connected, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        id = state_->resolveDeviceId(id);

        const std::size_t deviceIndex = state_->findDeviceIndex(id);
        if(deviceIndex == state_->devices.size())
        {
            return Status(StatusCode::NotFound);
        }

        Types::DeviceInfo &device = state_->devices[deviceIndex];
        if(device.connected == connected)
        {
            return {};
        }

        // Apply the connection state to every source and invalidate its controls.
        device.connected = connected;
        for(Types::SourceInfo &source : device.sources)
        {
            source.active = connected;
        }

        const std::uint64_t revision = ++state_->deviceRevision;
        device.descriptorRevision = revision;

        if(!connected)
        {
            for(const Types::ElementInfo &element : device.elements)
            {
                const std::size_t stateIndex = state_->findStateIndex(element.id);
                if(stateIndex == state_->states.size())
                {
                    continue;
                }

                Types::ElementState &elementState = state_->states[stateIndex];
                const bool previousKnown = elementState.validity == Types::ValueValidity::Valid;
                elementState.validity = Types::ValueValidity::Unavailable;
                state_->appendEvent({
                    .kind = Types::EventKind::ElementInvalidated,
                    .cause = cause,
                    .data =
                        Types::ElementEvent{
                            .id = element.id,
                            .value = elementState.value,
                            .previousValue = elementState.value,
                            .previousKnown = previousKnown,
                        },
                });
            }

            if(state_->health.activeDeviceCount != 0)
            {
                --state_->health.activeDeviceCount;
            }
        }
        else
        {
            for(const Types::ElementInfo &element : device.elements)
            {
                const std::size_t stateIndex = state_->findStateIndex(element.id);
                if(stateIndex != state_->states.size() && state_->states[stateIndex].validity == Types::ValueValidity::Unavailable)
                {
                    state_->states[stateIndex].validity = Types::ValueValidity::Unknown;
                }
            }

            ++state_->health.activeDeviceCount;
        }

        state_->appendEvent({
            .kind = connected ? Types::EventKind::DeviceConnected : Types::EventKind::DeviceDisconnected,
            .cause = cause,
            .data = Types::DeviceEvent{id, revision},
        });
        return {};
    }

    Status BackendWriter::setSourceConnected(Types::DeviceId deviceId, std::size_t sourceIndex, bool connected, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        deviceId = state_->resolveDeviceId(deviceId);
        const std::size_t deviceIndex = state_->findDeviceIndex(deviceId);
        if(deviceIndex == state_->devices.size())
        {
            return Status(StatusCode::NotFound);
        }

        Types::DeviceInfo &device = state_->devices[deviceIndex];
        if(sourceIndex >= device.sources.size())
        {
            return Status(StatusCode::NotFound);
        }

        // Update one source and the controls that depend on it.
        Types::SourceInfo &source = device.sources[sourceIndex];
        if(source.active == connected)
        {
            return {};
        }

        const bool previouslyConnected = device.connected;
        source.active = connected;
        device.connected = Helpers::hasActiveSource(device);

        for(const Types::ElementInfo &element : device.elements)
        {
            if(Helpers::belongsToSource(*state_, device, element, sourceIndex) &&
               !Helpers::hasActiveElementSource(*state_, device, element, sourceIndex))
            {
                const std::size_t stateIndex = state_->findStateIndex(element.id);
                if(stateIndex != state_->states.size())
                {
                    Types::ElementState &elementState = state_->states[stateIndex];
                    if(!connected)
                    {
                        const bool previousKnown = elementState.validity == Types::ValueValidity::Valid;
                        elementState.validity = Types::ValueValidity::Unavailable;
                        state_->appendEvent({
                            .kind = Types::EventKind::ElementInvalidated,
                            .cause = cause,
                            .data =
                                Types::ElementEvent{
                                    .id = element.id,
                                    .value = elementState.value,
                                    .previousValue = elementState.value,
                                    .previousKnown = previousKnown,
                                },
                        });
                    }
                    else if(elementState.validity == Types::ValueValidity::Unavailable)
                    {
                        elementState.validity = Types::ValueValidity::Unknown;
                    }
                }
            }
        }

        const std::uint64_t revision = ++state_->deviceRevision;
        device.descriptorRevision = revision;
        if(!previouslyConnected && device.connected)
        {
            ++state_->health.activeDeviceCount;
        }
        else if(previouslyConnected && !device.connected && state_->health.activeDeviceCount != 0)
        {
            --state_->health.activeDeviceCount;
        }

        const Types::EventKind kind = !previouslyConnected && device.connected   ? Types::EventKind::DeviceConnected
                                      : previouslyConnected && !device.connected ? Types::EventKind::DeviceDisconnected
                                                                                 : Types::EventKind::DeviceChanged;
        state_->appendEvent({
            .kind = kind,
            .cause = cause,
            .data = Types::DeviceEvent{device.id, revision},
        });
        return {};
    }

    Status BackendWriter::setSourceConnected(
        Types::DeviceId deviceId,
        Types::BackendKind backend,
        std::string_view persistentKey,
        bool connected,
        Types::EventCause cause) noexcept
    {
        const auto source = findSource(deviceId, backend, persistentKey);
        if(!source.ok())
        {
            return source.status();
        }

        return setSourceConnected(deviceId, source.value(), connected, cause);
    }

    Status BackendWriter::removeSource(Types::DeviceId device, std::size_t sourceIndex, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        device = state_->resolveDeviceId(device);
        const std::size_t deviceIndex = state_->findDeviceIndex(device);
        if(deviceIndex == state_->devices.size())
        {
            return Status(StatusCode::NotFound);
        }

        Types::DeviceInfo &current = state_->devices[deviceIndex];
        if(sourceIndex >= current.sources.size())
        {
            return Status(StatusCode::NotFound);
        }

        // Removing the final source removes the logical device.
        if(current.sources.size() == 1)
        {
            return removeDevice(current.id, cause);
        }

        try
        {
            Types::DeviceInfo updated = current;
            updated.sources.erase(updated.sources.begin() + static_cast<std::ptrdiff_t>(sourceIndex));
            updated.categories = Helpers::sourceCategories(updated.sources);
            updated.name = std::string(Helpers::preferredDeviceName(*state_, updated.sources, updated.name));

            for(auto element = updated.elements.begin(); element != updated.elements.end();)
            {
                bool hasRemainingSource = false;
                for(std::size_t remainingIndex = 0; remainingIndex < current.sources.size(); ++remainingIndex)
                {
                    if(remainingIndex != sourceIndex && Helpers::belongsToSource(*state_, current, *element, remainingIndex))
                    {
                        hasRemainingSource = true;
                        break;
                    }
                }

                if(!Helpers::belongsToSource(*state_, current, *element, sourceIndex) || hasRemainingSource)
                {
                    ++element;
                    continue;
                }

                const std::size_t stateIndex = state_->findStateIndex(element->id);
                if(stateIndex != state_->states.size())
                {
                    Types::ElementState &elementState = state_->states[stateIndex];
                    const bool previousKnown = elementState.validity == Types::ValueValidity::Valid;
                    elementState.validity = Types::ValueValidity::Unavailable;
                    state_->appendEvent({
                        .kind = Types::EventKind::ElementInvalidated,
                        .cause = cause,
                        .data =
                            Types::ElementEvent{
                                .id = element->id,
                                .value = elementState.value,
                                .previousValue = elementState.value,
                                .previousKnown = previousKnown,
                            },
                    });
                }
                state_->clearElementSuppressions(element->id);
                element = updated.elements.erase(element);
            }

            const bool previouslyConnected = current.connected;
            updated.connected = Helpers::hasActiveSource(updated);
            const std::uint64_t revision = state_->deviceRevision + 1;
            updated.descriptorRevision = revision;
            current = std::move(updated);
            state_->deviceRevision = revision;

            for(auto binding = state_->elementSourceBindings.begin(); binding != state_->elementSourceBindings.end();)
            {
                if(binding->device != current.id)
                {
                    ++binding;
                    continue;
                }

                if(binding->sourceIndex == sourceIndex)
                {
                    binding = state_->elementSourceBindings.erase(binding);
                }
                else
                {
                    if(binding->sourceIndex > sourceIndex)
                    {
                        --binding->sourceIndex;
                    }
                    ++binding;
                }
            }

            if(previouslyConnected && !current.connected && state_->health.activeDeviceCount != 0)
            {
                --state_->health.activeDeviceCount;
            }

            const Types::EventKind kind =
                previouslyConnected && !current.connected ? Types::EventKind::DeviceDisconnected : Types::EventKind::DeviceChanged;
            state_->appendEvent({
                .kind = kind,
                .cause = cause,
                .data = Types::DeviceEvent{current.id, revision},
            });
            return {};
        }
        catch(const std::bad_alloc &)
        {
            return Status(StatusCode::OutOfMemory);
        }
    }

    Status BackendWriter::removeDevice(Types::DeviceId id, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        id = state_->resolveDeviceId(id);

        const std::size_t deviceIndex = state_->findDeviceIndex(id);
        if(deviceIndex == state_->devices.size())
        {
            return Status(StatusCode::NotFound);
        }

        // Invalidate every retained control before removing the descriptor.
        const Types::DeviceInfo &device = state_->devices[deviceIndex];
        state_->elementSourceBindings.erase(
            std::remove_if(
                state_->elementSourceBindings.begin(),
                state_->elementSourceBindings.end(),
                [id](const SystemState::ElementSourceBinding &binding)
                {
                    return binding.device == id;
                }),
            state_->elementSourceBindings.end());
        for(const Types::ElementInfo &element : device.elements)
        {
            const std::size_t stateIndex = state_->findStateIndex(element.id);
            if(stateIndex == state_->states.size())
            {
                continue;
            }

            Types::ElementState &elementState = state_->states[stateIndex];
            const bool previousKnown = elementState.validity == Types::ValueValidity::Valid;
            elementState.validity = Types::ValueValidity::Unavailable;
            state_->appendEvent({
                .kind = Types::EventKind::ElementInvalidated,
                .cause = cause,
                .data =
                    Types::ElementEvent{
                        .id = element.id,
                        .value = elementState.value,
                        .previousValue = elementState.value,
                        .previousKnown = previousKnown,
                    },
            });
            state_->clearElementSuppressions(element.id);
        }

        const bool wasConnected = device.connected;
        const std::uint64_t revision = ++state_->deviceRevision;
        state_->devices.erase(state_->devices.begin() + static_cast<std::ptrdiff_t>(deviceIndex));
        if(wasConnected && state_->health.activeDeviceCount != 0)
        {
            --state_->health.activeDeviceCount;
        }

        state_->appendEvent({
            .kind = Types::EventKind::DeviceDisconnected,
            .cause = cause,
            .data = Types::DeviceEvent{id, revision},
        });
        return {};
    }
} // namespace GameWIP::Input::Internal
