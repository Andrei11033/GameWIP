/// @file devices.cpp
/// @brief Registers portable Input device descriptors.

#include "input/internal/backend_writer.h"
#include "input/internal/system_state.h"
#include "input/internal/helpers/backend_writer_helpers.h"
#include "input/internal/helpers/element_descriptor.h"
#include "input/internal/value.h"

#include <algorithm>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;
        using DeviceResult = GameWIP::Status::Types::Result<Types::DeviceId>;

        [[nodiscard]] DeviceResult failure(StatusCode code) noexcept
        {
            return DeviceResult::failure(Status(code));
        }

        [[nodiscard]] DeviceResult invalidElementDescriptorFailure(std::size_t index, std::string_view issue) noexcept
        {
            try
            {
                std::string message{"Invalid element descriptor (index="};
                message += std::to_string(index);
                message += "): ";
                message.append(issue);
                return DeviceResult::failure(Status::withDiagnostic(StatusCode::InvalidArgument, message));
            }
            catch(...)
            {
                return failure(StatusCode::InvalidArgument);
            }
        }

    } // namespace

    DeviceResult BackendWriter::registerDevice(Types::DeviceInfo &descriptor, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return failure(StatusCode::NotOpen);
        }

        if(descriptor.sources.empty())
        {
            return DeviceResult::failure(Status::withDiagnostic(StatusCode::InvalidArgument, "The device has no source descriptors."));
        }

        for(std::size_t index = 0; index < descriptor.elements.size(); ++index)
        {
            const Types::ElementInfo &element = descriptor.elements[index];
            const std::string_view issue =
                Helpers::elementDescriptorIssue(element.name, element.identity, element.kind, element.reporting, element.components);
            if(!issue.empty() || !Types::validControlCategories(element.categories))
            {
                return invalidElementDescriptorFailure(index, issue.empty() ? "control metadata contains an invalid category" : issue);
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
                Types::SourceInfo registeredSource = source;
                if(registeredSource.deviceName.empty())
                {
                    registeredSource.deviceName = descriptor.name;
                }
                updated.sources.push_back(std::move(registeredSource));
            }

            for(const Types::ElementInfo &sourceElement : descriptor.elements)
            {
                const Types::ControlKind sourceControlKind = sourceElement.controlKind == Types::ControlKind::Unknown
                                                                 ? Types::controlKindFromCategories(sourceElement.categories)
                                                                 : sourceElement.controlKind;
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
                       !Helpers::sameControlIdentity(existing->identity, sourceElement.identity) ||
                       existing->provenance != sourceElement.provenance || existing->decoder != sourceElement.decoder ||
                       !Helpers::sameComponents(existing->components, sourceElement.components))
                    {
                        return DeviceResult::failure(
                            Status::withDiagnostic(
                                StatusCode::InvalidArgument,
                                "A control with this persistent key conflicts with the existing control metadata."));
                    }

                    const Types::BackendKind candidateNameBackend = Helpers::controlNameBackend(sourceElement);
                    if(Helpers::controlNameBackendWins(*state_, candidateNameBackend, Helpers::controlNameBackend(*existing)))
                    {
                        existing->name = sourceElement.name;
                        existing->nameBackend = candidateNameBackend;
                    }
                    existing->categories |= sourceElement.categories;
                    existing->controlKind = Types::mergeControlKinds(existing->controlKind, sourceControlKind);
                    if(existing->controlKind == Types::ControlKind::Unknown)
                    {
                        existing->controlKind = Types::controlKindFromCategories(existing->categories);
                    }
                    existing->identity = Helpers::mergeControlIdentity(existing->identity, sourceElement.identity);

                    assignedElementIds.push_back(existing->id);
                    continue;
                }

                if(nextElementSlot == 0)
                {
                    return failure(StatusCode::SizeLimitExceeded);
                }

                Types::ElementInfo element = sourceElement;
                element.controlKind = sourceControlKind;
                element.id = {id, nextElementSlot++, 1};
                if(element.nameBackend == Types::BackendKind::Synthetic)
                {
                    element.nameBackend = element.authoritativeBackend;
                }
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
            updated.name = std::string(Helpers::preferredDeviceName(*state_, updated.sources, descriptor.name));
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
                state_->appendElementState(elementState);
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

    GameWIP::Status::Types::Result<std::size_t> BackendWriter::findSource(
        Types::DeviceId device,
        Types::BackendKind backend,
        std::string_view persistentKey) const noexcept
    {
        using SourceIndexResult = GameWIP::Status::Types::Result<std::size_t>;

        if(state_ == nullptr || !state_->open)
        {
            return SourceIndexResult::failure(Status(StatusCode::NotOpen));
        }

        device = state_->resolveDeviceId(device);
        const std::size_t deviceIndex = state_->findDeviceIndex(device);
        if(deviceIndex == state_->devices.size())
        {
            return SourceIndexResult::failure(Status(StatusCode::NotFound));
        }

        const std::vector<Types::SourceInfo> &sources = state_->devices[deviceIndex].sources;
        std::size_t match = sources.size();
        for(std::size_t index = 0; index < sources.size(); ++index)
        {
            const Types::SourceInfo &source = sources[index];
            if(source.backend != backend || source.persistentKey != persistentKey)
            {
                continue;
            }

            if(match != sources.size())
            {
                return SourceIndexResult::failure(Status(StatusCode::AlreadyExists));
            }
            match = index;
        }

        return match == sources.size() ? SourceIndexResult::failure(Status(StatusCode::NotFound)) : SourceIndexResult::success(match);
    }
} // namespace GameWIP::Input::Internal
