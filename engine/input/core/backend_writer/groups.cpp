/// @file groups.cpp
/// @brief Merges backend device identities into logical Input devices.

#include "input/internal/backend_writer.h"
#include "input/internal/system_state.h"
#include "input/internal/helpers/backend_writer_helpers.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <limits>
#include <new>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] Status validateSuppressionMerges(
            const SystemState &state,
            const std::vector<std::pair<Types::ElementId, Types::ElementId>> &remaps) noexcept
        {
            const std::uint64_t maximumCount = std::numeric_limits<std::uint32_t>::max();
            for(std::size_t index = 0; index < remaps.size(); ++index)
            {
                const Types::ElementId destination = remaps[index].second;
                if(remaps[index].first.slot == 0 || destination.slot == 0)
                {
                    return Status(StatusCode::InvalidData);
                }

                const std::size_t destinationIndex = static_cast<std::size_t>(destination.slot - 1);
                if(destinationIndex >= state.elementSuppressionCounts.size())
                {
                    return Status(StatusCode::InvalidData);
                }

                const bool alreadyChecked = std::any_of(
                    remaps.begin(),
                    remaps.begin() + static_cast<std::ptrdiff_t>(index),
                    [destination](const auto &candidate)
                    {
                        return candidate.second == destination && candidate.first.slot != destination.slot;
                    });
                if(alreadyChecked || remaps[index].first.slot == destination.slot)
                {
                    continue;
                }

                std::uint64_t mergedCount = state.elementSuppressionCounts[destinationIndex];
                for(const auto &[source, target] : remaps)
                {
                    if(target != destination || source.slot == target.slot)
                    {
                        continue;
                    }

                    const std::size_t sourceIndex = static_cast<std::size_t>(source.slot - 1);
                    if(sourceIndex >= state.elementSuppressionCounts.size())
                    {
                        return Status(StatusCode::InvalidData);
                    }

                    mergedCount += state.elementSuppressionCounts[sourceIndex];
                    if(mergedCount > maximumCount)
                    {
                        return Status(StatusCode::SizeLimitExceeded);
                    }
                }
            }
            return {};
        }

    } // namespace

    Status BackendWriter::groupDevices(
        std::span<const Types::DeviceId> devices,
        std::string_view persistentKey,
        Types::IdentityConfidence confidence,
        Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        if(devices.size() < 2 || persistentKey.empty() || confidence != Types::IdentityConfidence::DeviceUnique)
        {
            return Status(StatusCode::InvalidArgument);
        }

        try
        {
            std::vector<std::size_t> indices{};
            indices.reserve(devices.size());
            for(const Types::DeviceId id : devices)
            {
                const std::size_t index = state_->findDeviceIndex(state_->resolveDeviceId(id));
                if(index == state_->devices.size())
                {
                    return Status(StatusCode::NotFound);
                }

                if(std::find(indices.begin(), indices.end(), index) == indices.end())
                {
                    indices.push_back(index);
                }
            }

            if(indices.empty())
            {
                return Status(StatusCode::NotFound);
            }

            const Types::DeviceId targetId = state_->devices[indices.front()].id;
            if(indices.size() == 1)
            {
                const Types::DeviceInfo &existing = state_->devices[indices.front()];
                if(existing.persistentKey == persistentKey && existing.identityConfidence == confidence)
                {
                    return {};
                }
            }

            Types::DeviceInfo merged = state_->devices[indices.front()];
            std::vector<std::string> identityKeys{};
            const bool mergedConnected = std::any_of(
                indices.begin(),
                indices.end(),
                [this](std::size_t index)
                {
                    return state_->devices[index].connected;
                });
            const std::size_t connectedBefore = static_cast<std::size_t>(std::count_if(
                indices.begin(),
                indices.end(),
                [this](std::size_t index)
                {
                    return state_->devices[index].connected;
                }));
            std::vector<std::pair<Types::ElementId, Types::ElementId>> elementRemaps{};
            std::vector<Types::DeviceId> mergedIds{};
            std::vector<std::size_t> eraseIndices{};
            std::vector<std::size_t> sourceOffsets(indices.size());
            mergedIds.reserve(indices.size() - 1);
            eraseIndices.reserve(indices.size() - 1);
            identityKeys.reserve(indices.size() + 1);
            elementRemaps.reserve(16);

            for(const std::size_t index : indices)
            {
                const std::string &key = state_->devices[index].persistentKey;
                if(!key.empty() && std::find(identityKeys.begin(), identityKeys.end(), key) == identityKeys.end())
                {
                    identityKeys.push_back(key);
                }
            }
            if(std::find(identityKeys.begin(), identityKeys.end(), persistentKey) == identityKeys.end())
            {
                identityKeys.emplace_back(persistentKey);
            }

            // Refuse to take over an identity already owned by another device.
            for(const std::string &key : identityKeys)
            {
                for(std::size_t candidateIndex = 0; candidateIndex < state_->devices.size(); ++candidateIndex)
                {
                    const bool selected = std::find(indices.begin(), indices.end(), candidateIndex) != indices.end();
                    if(!selected && state_->devices[candidateIndex].persistentKey == key)
                    {
                        return Status(StatusCode::ResourceBusy);
                    }
                }

                const auto existingAlias = std::find_if(
                    state_->deviceIdentityAliases.begin(),
                    state_->deviceIdentityAliases.end(),
                    [&key](const SystemState::DeviceIdentityAlias &entry)
                    {
                        return entry.key == key;
                    });
                if(existingAlias != state_->deviceIdentityAliases.end())
                {
                    const Types::DeviceId existingDevice = state_->resolveDeviceId(existingAlias->device);
                    if(existingDevice != targetId && state_->findDeviceIndex(existingDevice) != state_->devices.size())
                    {
                        return Status(StatusCode::ResourceBusy);
                    }
                }
            }

            // Validate and combine all selected descriptors before mutating session state.
            for(std::size_t selected = 1; selected < indices.size(); ++selected)
            {
                const Types::DeviceInfo &sourceDevice = state_->devices[indices[selected]];
                eraseIndices.push_back(indices[selected]);
                merged.sources.reserve(merged.sources.size() + sourceDevice.sources.size());
                merged.elements.reserve(merged.elements.size() + sourceDevice.elements.size());
                sourceOffsets[selected] = merged.sources.size();

                for(const Types::SourceInfo &source : sourceDevice.sources)
                {
                    if(Helpers::hasSource(merged, source))
                    {
                        return Status(StatusCode::AlreadyOpen);
                    }
                    merged.sources.push_back(source);
                }

                for(const Types::ElementInfo &sourceElement : sourceDevice.elements)
                {
                    const Types::ControlKind sourceControlKind = sourceElement.controlKind == Types::ControlKind::Unknown
                                                                     ? Types::controlKindFromCategories(sourceElement.categories)
                                                                     : sourceElement.controlKind;
                    const auto existing = std::find_if(
                        merged.elements.begin(),
                        merged.elements.end(),
                        [&sourceElement](const auto &candidate)
                        {
                            return !sourceElement.persistentKey.empty() && candidate.persistentKey == sourceElement.persistentKey;
                        });
                    if(existing != merged.elements.end())
                    {
                        if(existing->kind != sourceElement.kind || existing->reporting != sourceElement.reporting ||
                           !Helpers::sameControlIdentity(existing->identity, sourceElement.identity) ||
                           !Helpers::sameComponents(existing->components, sourceElement.components))
                        {
                            return Status(StatusCode::InvalidArgument);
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
                        elementRemaps.emplace_back(sourceElement.id, existing->id);
                        continue;
                    }

                    Types::ElementInfo element = sourceElement;
                    element.controlKind = sourceControlKind;
                    element.id.device = targetId;
                    if(element.nameBackend == Types::BackendKind::Synthetic)
                    {
                        element.nameBackend = element.authoritativeBackend;
                    }
                    elementRemaps.emplace_back(sourceElement.id, element.id);
                    merged.elements.push_back(std::move(element));
                }

                merged.connected = merged.connected || sourceDevice.connected;
                if(merged.manufacturer.empty())
                {
                    merged.manufacturer = sourceDevice.manufacturer;
                }
                if(!merged.vendorId.has_value())
                {
                    merged.vendorId = sourceDevice.vendorId;
                }
                if(!merged.productId.has_value())
                {
                    merged.productId = sourceDevice.productId;
                }
                mergedIds.push_back(sourceDevice.id);
            }

            // Validate suppression-count transfers before mutating session state.
            if(const Status suppressionStatus = validateSuppressionMerges(*state_, elementRemaps); !suppressionStatus.ok())
            {
                return suppressionStatus;
            }

            merged.persistentKey.assign(persistentKey);
            merged.identityConfidence = confidence;
            merged.name = std::string(Helpers::preferredDeviceName(*state_, merged.sources, merged.name));
            merged.categories |= Helpers::sourceCategories(merged.sources);
            const std::uint64_t revision = state_->deviceRevision + 1;
            merged.descriptorRevision = revision;

            state_->deviceAliases.reserve(state_->deviceAliases.size() + mergedIds.size());
            state_->elementAliases.reserve(state_->elementAliases.size() + elementRemaps.size());
            state_->deviceIdentityAliases.reserve(state_->deviceIdentityAliases.size() + identityKeys.size());
            state_->devices[indices.front()] = std::move(merged);

            if(state_->health.activeDeviceCount >= connectedBefore)
            {
                state_->health.activeDeviceCount -= connectedBefore;
            }
            else
            {
                state_->health.activeDeviceCount = 0;
            }
            if(mergedConnected)
            {
                ++state_->health.activeDeviceCount;
            }

            // Preserve element slots so existing backend bindings can resolve through aliases.
            for(const auto &[oldId, newId] : elementRemaps)
            {
                if(oldId == newId)
                {
                    continue;
                }

                state_->mergeElementSuppressions(oldId, newId);
                state_->elementAliases.emplace_back(oldId, newId);
                const std::size_t stateIndex = static_cast<std::size_t>(oldId.slot - 1);
                if(stateIndex < state_->states.size() && state_->states[stateIndex].id == oldId)
                {
                    if(oldId.device != newId.device && oldId.slot == newId.slot)
                    {
                        state_->states[stateIndex].id = newId;
                    }
                    else
                    {
                        state_->states[stateIndex].validity = Types::ValueValidity::Unavailable;
                    }
                }
            }

            for(const Types::DeviceId oldId : mergedIds)
            {
                state_->deviceAliases.emplace_back(oldId, targetId);
            }

            // Retarget source ownership alongside the merged descriptors.
            for(SystemState::ElementSourceBinding &binding : state_->elementSourceBindings)
            {
                for(std::size_t selected = 1; selected < indices.size(); ++selected)
                {
                    if(binding.device == mergedIds[selected - 1])
                    {
                        binding.device = targetId;
                        binding.sourceIndex += sourceOffsets[selected];
                        break;
                    }
                }

                binding.element = state_->resolveElementId(binding.element);
            }

            for(std::string &key : identityKeys)
            {
                const auto existingAlias = std::find_if(
                    state_->deviceIdentityAliases.begin(),
                    state_->deviceIdentityAliases.end(),
                    [&key](const SystemState::DeviceIdentityAlias &entry)
                    {
                        return entry.key == key;
                    });
                if(existingAlias == state_->deviceIdentityAliases.end())
                {
                    state_->deviceIdentityAliases.push_back({std::move(key), targetId});
                }
                else
                {
                    existingAlias->device = targetId;
                }
            }

            // Keep queued events ordered while retargeting the merged identities.
            for(Types::Event &event : state_->pendingEvents)
            {
                if(auto *element = std::get_if<Types::ElementEvent>(&event.data); element != nullptr)
                {
                    element->id = state_->resolveElementId(element->id);
                }
                else if(auto *device = std::get_if<Types::DeviceEvent>(&event.data); device != nullptr)
                {
                    const Types::DeviceId original = device->id;
                    device->id = state_->resolveDeviceId(device->id);
                    if(device->id != original &&
                       (event.kind == Types::EventKind::DeviceConnected || event.kind == Types::EventKind::DeviceDisconnected))
                    {
                        event.kind = Types::EventKind::DeviceChanged;
                        event.cause = Types::EventCause::SourceChanged;
                    }
                }
            }
            for(Types::Event &event : state_->pendingCoalescedValueEvents)
            {
                if(auto *element = std::get_if<Types::ElementEvent>(&event.data); element != nullptr)
                {
                    element->id = state_->resolveElementId(element->id);
                }
            }
            state_->rebuildCoalescedValueEventIndex();

            std::sort(eraseIndices.begin(), eraseIndices.end(), std::greater<>{});
            for(const std::size_t eraseIndex : eraseIndices)
            {
                state_->devices.erase(state_->devices.begin() + static_cast<std::ptrdiff_t>(eraseIndex));
            }

            state_->deviceRevision = revision;
            state_->appendEvent({
                .kind = Types::EventKind::DeviceChanged,
                .cause = cause,
                .data = Types::DeviceEvent{targetId, revision},
            });
            return {};
        }
        catch(const std::bad_alloc &)
        {
            return Status(StatusCode::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Internal
