/// @file devices.cpp
/// @brief Registers portable Input device descriptors.

#include "input/internal/backend_writer.h"
#include "input/internal/system_state.h"
#include "input/internal/helpers/backend_writer_helpers.h"
#include "input/internal/helpers/element_descriptor.h"
#include "input/internal/value.h"

#include <algorithm>
#include <new>
#include <vector>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using Status = GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;
        using DeviceResult = GameWIP::Status::Types::Result<Types::DeviceId>;

        [[nodiscard]] DeviceResult failure(StatusCode code) noexcept
        {
            return DeviceResult::failure(Status(code));
        }

    } // namespace

    DeviceResult BackendWriter::registerDevice(Types::DeviceInfo &descriptor, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return failure(StatusCode::NotOpen);
        }

        if(descriptor.name.empty() || descriptor.sources.empty())
        {
            return failure(StatusCode::InvalidArgument);
        }

        for(const Types::ElementInfo &element : descriptor.elements)
        {
            if(!Helpers::validElementDescriptor(element.name, element.identity, element.kind, element.reporting, element.components))
            {
                return failure(StatusCode::InvalidArgument);
            }
        }

        try
        {
            // Resolve the logical target and reserve runtime identities.
            const std::size_t targetIndex = Helpers::findMergeTarget(*state_, descriptor);
            const bool newDevice = targetIndex == state_->devices.size();

            // Keep each backend source identity unique across the session.
            for(const Types::SourceInfo &source : descriptor.sources)
            {
                if(source.persistentKey.empty())
                {
                    continue;
                }

                for(std::size_t deviceIndex = 0; deviceIndex < state_->devices.size(); ++deviceIndex)
                {
                    if(deviceIndex == targetIndex)
                    {
                        continue;
                    }

                    if(Helpers::hasSource(state_->devices[deviceIndex], source))
                    {
                        return failure(StatusCode::AlreadyExists);
                    }
                }
            }

            if(newDevice && state_->nextDeviceSlot == 0)
            {
                return failure(StatusCode::SizeLimitExceeded);
            }
            const bool previouslyConnected = !newDevice && state_->devices[targetIndex].connected;
            const Types::DeviceId id = newDevice ? Types::DeviceId{state_->instance, state_->nextDeviceSlot, 1} : state_->devices[targetIndex].id;
            const std::uint32_t nextDeviceSlot = newDevice ? state_->nextDeviceSlot + 1 : state_->nextDeviceSlot;
            std::uint32_t nextElementSlot = state_->nextElementSlot;
            Types::DeviceInfo updated = newDevice ? descriptor : state_->devices[targetIndex];
            std::vector<std::size_t> addedSourceIndexes{};
            std::vector<Types::ElementState> newStates{};
            std::vector<Types::ElementId> assignedElementIds{};

            updated.id = id;

            if(newDevice)
            {
                updated.sources.clear();
                updated.elements.clear();
            }

            // Merge source and control descriptors into a local copy.
            updated.sources.reserve(updated.sources.size() + descriptor.sources.size());
            updated.elements.reserve(updated.elements.size() + descriptor.elements.size());
            addedSourceIndexes.reserve(descriptor.sources.size());
            newStates.reserve(descriptor.elements.size());
            assignedElementIds.reserve(descriptor.elements.size());

            for(const Types::SourceInfo &source : descriptor.sources)
            {
                if(Helpers::hasSource(updated, source))
                {
                    return failure(StatusCode::AlreadyOpen);
                }

                addedSourceIndexes.push_back(updated.sources.size());
                updated.sources.push_back(source);
            }

            for(const Types::ElementInfo &sourceElement : descriptor.elements)
            {
                if(Helpers::hasElementKey(updated, sourceElement))
                {
                    const auto existing = std::find_if(
                        updated.elements.begin(),
                        updated.elements.end(),
                        [&sourceElement](const auto &candidate)
                        {
                            return candidate.persistentKey == sourceElement.persistentKey;
                        });
                    if(existing->kind != sourceElement.kind || existing->reporting != sourceElement.reporting ||
                       existing->identity != sourceElement.identity || !Helpers::sameComponents(existing->components, sourceElement.components))
                    {
                        return failure(StatusCode::InvalidArgument);
                    }

                    assignedElementIds.push_back(existing->id);
                    continue;
                }

                if(nextElementSlot == 0)
                {
                    return failure(StatusCode::SizeLimitExceeded);
                }

                Types::ElementInfo element = sourceElement;
                element.id = {id, nextElementSlot++, 1};
                assignedElementIds.push_back(element.id);
                newStates.push_back({
                    .id = element.id,
                    .reporting = element.reporting,
                    .value = zeroValue(element.kind),
                    .validity = Types::ValueValidity::Unknown,
                });
                updated.elements.push_back(std::move(element));
            }

            // Retain ownership for controls whose keys do not identify their source.
            std::vector<SystemState::ElementSourceBinding> newSourceBindings{};
            for(std::size_t elementIndex = 0; elementIndex < descriptor.elements.size(); ++elementIndex)
            {
                const Types::ElementInfo &element = descriptor.elements[elementIndex];
                std::size_t matchingSource = descriptor.sources.size();
                for(std::size_t sourceIndex = 0; sourceIndex < descriptor.sources.size(); ++sourceIndex)
                {
                    if(descriptor.sources[sourceIndex].backend != element.authoritativeBackend)
                    {
                        continue;
                    }

                    if(matchingSource != descriptor.sources.size())
                    {
                        matchingSource = descriptor.sources.size();
                        break;
                    }
                    matchingSource = sourceIndex;
                }

                if(matchingSource == descriptor.sources.size() || Helpers::elementKeyBelongsToSource(element, descriptor.sources[matchingSource]))
                {
                    continue;
                }

                newSourceBindings.push_back({
                    .element = assignedElementIds[elementIndex],
                    .device = id,
                    .sourceIndex = addedSourceIndexes[matchingSource],
                });
            }

            updated.connected = Helpers::hasActiveSource(updated);
            if(updated.name.empty())
            {
                updated.name = descriptor.name;
            }
            if(updated.manufacturer.empty())
            {
                updated.manufacturer = descriptor.manufacturer;
            }
            if(!updated.vendorId.has_value())
            {
                updated.vendorId = descriptor.vendorId;
            }
            if(!updated.productId.has_value())
            {
                updated.productId = descriptor.productId;
            }
            if(static_cast<unsigned int>(descriptor.identityConfidence) > static_cast<unsigned int>(updated.identityConfidence))
            {
                updated.identityConfidence = descriptor.identityConfidence;
            }
            updated.categories |= Helpers::sourceCategories(updated.sources);

            // Commit the descriptor and initial control states.
            const std::uint64_t revision = state_->deviceRevision + 1;
            updated.descriptorRevision = revision;

            state_->devices.reserve(state_->devices.size() + (newDevice ? 1 : 0));
            state_->states.reserve(state_->states.size() + newStates.size());
            state_->elementSuppressionCounts.reserve(state_->elementSuppressionCounts.size() + newStates.size());
            state_->elementSourceBindings.reserve(state_->elementSourceBindings.size() + newSourceBindings.size());

            // Publish one device lifecycle event for the descriptor update.
            if(newDevice)
            {
                state_->devices.push_back(std::move(updated));
            }
            else
            {
                state_->devices[targetIndex] = std::move(updated);
            }

            for(Types::ElementState &elementState : newStates)
            {
                state_->appendElementState(std::move(elementState));
            }
            for(const SystemState::ElementSourceBinding &binding : newSourceBindings)
            {
                state_->elementSourceBindings.push_back(binding);
            }

            state_->nextDeviceSlot = nextDeviceSlot;
            state_->nextElementSlot = nextElementSlot;
            state_->deviceRevision = revision;
            const Types::DeviceInfo &registered = state_->devices[newDevice ? state_->devices.size() - 1 : targetIndex];

            if(!previouslyConnected && registered.connected)
            {
                ++state_->health.activeDeviceCount;
            }
            else if(previouslyConnected && !registered.connected && state_->health.activeDeviceCount != 0)
            {
                --state_->health.activeDeviceCount;
            }

            if(newDevice)
            {
                if(registered.connected)
                {
                    state_->appendEvent({
                        .kind = Types::EventKind::DeviceConnected,
                        .cause = cause,
                        .data = Types::DeviceEvent{id, revision},
                    });
                }
            }
            else
            {
                const Types::EventKind kind = !previouslyConnected && registered.connected   ? Types::EventKind::DeviceConnected
                                              : previouslyConnected && !registered.connected ? Types::EventKind::DeviceDisconnected
                                                                                             : Types::EventKind::DeviceChanged;
                state_->appendEvent({
                    .kind = kind,
                    .cause = cause,
                    .data = Types::DeviceEvent{id, revision},
                });
            }

            descriptor.id = id;
            descriptor.connected = registered.connected;
            descriptor.descriptorRevision = revision;
            for(std::size_t index = 0; index < descriptor.elements.size(); ++index)
            {
                descriptor.elements[index].id = assignedElementIds[index];
            }

            return DeviceResult::success(id);
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Internal
