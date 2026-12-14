/// @file apply_standard_ids.cpp
/// @brief Applies decoder-assigned standard identities to existing controls.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <utility>
#include <vector>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;
    } // namespace

    OperationResult Internal::DecoderManager::applyStandardIds(SystemState &state)
    {
        if(!standardIdsDirty_)
        {
            return OperationResult::success();
        }

        // Index backend descriptors for decoder proposal lookups.
        struct DescriptorIndex
        {
            std::uint64_t source = 0;
            std::uint32_t slot = 0;
            std::size_t index = 0;
        };

        std::vector<DescriptorIndex> descriptorLookup{};
        descriptorLookup.reserve(elements_.size());
        for(std::size_t index = 0; index < elements_.size(); ++index)
        {
            const BackendElementRef element = elements_[index].id;
            descriptorLookup.push_back({.source = element.source.value, .slot = element.slot, .index = index});
        }
        std::sort(
            descriptorLookup.begin(),
            descriptorLookup.end(),
            [](const DescriptorIndex &left, const DescriptorIndex &right)
            {
                return std::tie(left.source, left.slot) < std::tie(right.source, right.slot);
            });

        // Emit one descriptor revision for each device whose identity changes.
        std::vector<Types::DeviceId> changedDevices{};
        changedDevices.reserve(state.devices.size());

        const auto flushDeviceChanges = [&state, &changedDevices] -> Status
        {
            for(const Types::DeviceId changedDevice : changedDevices)
            {
                const std::size_t deviceIndex = state.findDeviceIndex(changedDevice);
                if(deviceIndex == state.devices.size())
                {
                    return Status(StatusCode::NotFound);
                }

                Types::DeviceInfo &device = state.devices[deviceIndex];
                const std::uint64_t revision = ++state.deviceRevision;
                device.descriptorRevision = revision;
                state.appendEvent({
                    .kind = Types::EventKind::DeviceChanged,
                    .cause = Types::EventCause::SourceChanged,
                    .data = Types::DeviceEvent{device.id, revision},
                });
            }
            changedDevices.clear();
            return {};
        };

        const auto failAndFlush = [&flushDeviceChanges](const Status &status) -> OperationResult
        {
            const Status flushStatus = flushDeviceChanges();
            return OperationResult::failure(flushStatus.ok() ? status : flushStatus);
        };

        const auto publishStandardId = [&state, &changedDevices](Types::ElementInfo &element, std::optional<Types::StandardId> standard) -> Status
        {
            if(element.identity.standard == standard)
            {
                return {};
            }

            const std::size_t deviceIndex = state.findDeviceIndex(element.id.device);
            if(deviceIndex == state.devices.size())
            {
                return Status(StatusCode::NotFound);
            }

            Types::DeviceInfo &device = state.devices[deviceIndex];
            element.identity.standard = standard;
            if(std::find(changedDevices.begin(), changedDevices.end(), device.id) == changedDevices.end())
            {
                changedDevices.push_back(device.id);
            }
            return {};
        };

        const auto findBackendDescriptor = [this, &descriptorLookup](BackendElementRef element)
        {
            const auto found = std::lower_bound(
                descriptorLookup.begin(),
                descriptorLookup.end(),
                std::pair{element.source.value, element.slot},
                [](const DescriptorIndex &candidate, const auto &key)
                {
                    return std::pair{candidate.source, candidate.slot} < key;
                });
            if(found == descriptorLookup.end() || found->source != element.source.value || found->slot != element.slot)
            {
                return elements_.end();
            }
            return elements_.begin() + static_cast<std::ptrdiff_t>(found->index);
        };

        const auto hasOtherOwner = [this, &findBackendDescriptor](
                                       const Entry &owner,
                                       BackendElementRef element,
                                       Types::ElementId logicalElement,
                                       Types::StandardId standard) noexcept
        {
            for(const Entry &candidate : entries_)
            {
                for(const Entry::StandardIdRecord &record : candidate.standardIds)
                {
                    if((&candidate == &owner && record.element == element) || record.standard != standard)
                    {
                        continue;
                    }
                    const auto descriptor = findBackendDescriptor(record.element);
                    if(descriptor != elements_.end() && descriptor->reported && descriptor->element == logicalElement)
                    {
                        return true;
                    }
                }
            }
            return false;
        };

        // Retire identities for backend controls that disappeared before their decoder could clear them.
        for(Entry &entry : entries_)
        {
            auto record = entry.standardIds.begin();
            while(record != entry.standardIds.end())
            {
                const auto descriptor = findBackendDescriptor(record->element);
                Types::ElementInfo *element = descriptor == elements_.end() ? nullptr : state.findElement(descriptor->element);
                if(descriptor != elements_.end() && descriptor->reported && element != nullptr)
                {
                    ++record;
                    continue;
                }

                const Types::StandardId oldStandard = record->standard;
                const BackendElementRef backendElement = record->element;
                if(element != nullptr && element->identity.standard == oldStandard && !hasOtherOwner(entry, backendElement, element->id, oldStandard))
                {
                    if(const Status status = publishStandardId(*element, std::nullopt); !status.ok())
                    {
                        return failAndFlush(status);
                    }
                }
                record = entry.standardIds.erase(record);
            }
        }

        // Apply each enabled decoder's identity proposals.
        for(const DecoderProposalBatch &batch : proposalBatches_)
        {
            const auto entry = std::find_if(
                entries_.begin(),
                entries_.end(),
                [&batch](const Entry &candidate)
                {
                    return candidate.enabled && candidate.id == batch.decoderId;
                });
            if(entry == entries_.end())
            {
                continue;
            }

            for(const DecoderProposal &proposal : batch.proposals)
            {
                if(proposal.kind != DecoderProposal::Kind::SetStandardId)
                {
                    continue;
                }

                const auto descriptor = findBackendDescriptor(proposal.element);
                if(descriptor == elements_.end())
                {
                    if(proposal.standard.has_value())
                    {
                        return failAndFlush(Status(StatusCode::NotFound));
                    }
                    continue;
                }

                auto owned = std::find_if(
                    entry->standardIds.begin(),
                    entry->standardIds.end(),
                    [&proposal](const Entry::StandardIdRecord &record)
                    {
                        return record.element == proposal.element;
                    });

                Types::ElementInfo *element = state.findElement(descriptor->element);
                if(!proposal.standard.has_value())
                {
                    if(owned == entry->standardIds.end())
                    {
                        continue;
                    }

                    const Types::StandardId oldStandard = owned->standard;
                    entry->standardIds.erase(owned);
                    if(element != nullptr && element->identity.standard == oldStandard &&
                       !hasOtherOwner(*entry, proposal.element, element->id, oldStandard))
                    {
                        if(const Status status = publishStandardId(*element, std::nullopt); !status.ok())
                        {
                            return failAndFlush(status);
                        }
                    }
                    continue;
                }

                if(!descriptor->reported || element == nullptr)
                {
                    return failAndFlush(Status(StatusCode::NotFound));
                }

                const Types::StandardId standard = *proposal.standard;
                if(element->identity.standard.has_value() && element->identity.standard != proposal.standard &&
                   (owned == entry->standardIds.end() || *element->identity.standard != owned->standard ||
                    hasOtherOwner(*entry, proposal.element, element->id, *element->identity.standard)))
                {
                    return failAndFlush(Status(StatusCode::AlreadyExists));
                }

                // A decoder must not claim ownership of an identity already supplied by a backend or another system layer.
                if(owned == entry->standardIds.end() && element->identity.standard == proposal.standard)
                {
                    continue;
                }

                if(owned == entry->standardIds.end())
                {
                    entry->standardIds.push_back({.element = proposal.element, .standard = standard});
                }
                else
                {
                    owned->standard = standard;
                }

                if(const Status status = publishStandardId(*element, standard); !status.ok())
                {
                    return failAndFlush(status);
                }
            }
        }

        // Publish accumulated descriptor revisions after all assignments succeed.
        if(const Status status = flushDeviceChanges(); !status.ok())
        {
            return OperationResult::failure(status);
        }
        standardIdsDirty_ = false;
        return OperationResult::success();
    }
} // namespace GameWIP::Input
