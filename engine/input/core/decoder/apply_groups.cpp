/// @file apply_groups.cpp
/// @brief Applies decoder source groups and refreshes source bindings.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"
#include "input/internal/backend_writer.h"
#include "input/internal/helpers/decoder_helpers.h"

#include <algorithm>
#include <iterator>
#include <string_view>
#include <vector>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        struct SourceLocation
        {
            std::size_t deviceIndex = 0;
            std::size_t sourceIndex = 0;
        };

        struct GroupedSourceBinding
        {
            Internal::DecoderSourceRecord *record = nullptr;
            std::size_t mergedSourceIndex = 0;
        };

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(Status(code));
        }

        [[nodiscard]] bool locateSource(Internal::SystemState &state, Internal::DecoderSourceRecord &record, SourceLocation &location) noexcept
        {
            std::size_t matches = 0;
            bool hasPreferred = false;
            SourceLocation preferred{};
            for(std::size_t deviceIndex = 0; deviceIndex < state.devices.size(); ++deviceIndex)
            {
                const Types::DeviceInfo &device = state.devices[deviceIndex];
                for(std::size_t sourceIndex = 0; sourceIndex < device.sources.size(); ++sourceIndex)
                {
                    const Types::SourceInfo &source = device.sources[sourceIndex];
                    const bool matchesSource =
                        !record.descriptor.persistentKey.empty()
                            ? source.backend == record.descriptor.backend && source.persistentKey == record.descriptor.persistentKey
                            : state.resolveDeviceId(record.device) == device.id && source.persistentKey.empty() &&
                                  source.backend == record.descriptor.backend && source.backendName == record.descriptor.backendName &&
                                  source.vendorId == record.descriptor.vendorId && source.productId == record.descriptor.productId;
                    if(!matchesSource)
                    {
                        continue;
                    }

                    location = {deviceIndex, sourceIndex};
                    ++matches;
                    if(state.resolveDeviceId(record.device) == device.id && sourceIndex == record.sourceIndex)
                    {
                        preferred = location;
                        hasPreferred = true;
                    }
                }
            }

            if(matches == 1 || hasPreferred)
            {
                if(hasPreferred)
                {
                    location = preferred;
                }
                return true;
            }
            return false;
        }

        [[nodiscard]] OperationResult prioritizeExistingGroupIdentity(
            Internal::SystemState &state,
            std::string_view identityKey,
            std::vector<Types::DeviceId> &devices,
            std::vector<std::size_t> &sourceOffsets,
            std::vector<Types::DeviceId> &groupMembers)
        {
            const auto alias = std::find_if(
                state.deviceIdentityAliases.begin(),
                state.deviceIdentityAliases.end(),
                [identityKey](const Internal::SystemState::DeviceIdentityAlias &candidate)
                {
                    return candidate.key == identityKey;
                });
            if(alias == state.deviceIdentityAliases.end())
            {
                return OperationResult::success();
            }

            // Reuse a retained identity owner when a reconnect proposes another source first.
            const Types::DeviceId canonicalId = state.resolveDeviceId(alias->device);
            const std::size_t canonicalIndex = state.findDeviceIndex(canonicalId);
            if(canonicalIndex == state.devices.size())
            {
                return OperationResult::success();
            }

            auto selected = std::find(devices.begin(), devices.end(), canonicalId);
            if(selected == devices.end())
            {
                if(state.devices[canonicalIndex].connected)
                {
                    return failure(StatusCode::ResourceBusy);
                }

                devices.insert(devices.begin(), canonicalId);
            }
            else if(selected != devices.begin())
            {
                std::rotate(devices.begin(), selected, std::next(selected));
            }

            // Rebuild offsets after changing the merge order.
            groupMembers.assign(devices.begin(), devices.end());
            sourceOffsets.clear();
            sourceOffsets.reserve(devices.size());

            std::size_t sourceCount = 0;
            for(const Types::DeviceId device : devices)
            {
                const std::size_t deviceIndex = state.findDeviceIndex(device);
                if(deviceIndex == state.devices.size())
                {
                    return failure(StatusCode::NotFound);
                }

                sourceOffsets.push_back(sourceCount);
                sourceCount += state.devices[deviceIndex].sources.size();
            }

            return OperationResult::success();
        }
    } // namespace

    OperationResult Internal::DecoderManager::applyGroups(SystemState &state)
    {
        BackendWriter writer{state};
        for(const DecoderProposalBatch &batch : proposalBatches_)
        {
            for(const DecoderProposal &proposal : batch.proposals)
            {
                if(proposal.kind != DecoderProposal::Kind::GroupSources)
                {
                    continue;
                }

                std::vector<Types::DeviceId> groupMembers{};
                std::vector<Types::DeviceId> devices{};
                std::vector<std::size_t> sourceOffsets{};
                std::vector<GroupedSourceBinding> bindings{};
                groupMembers.reserve(proposal.sources.size());
                devices.reserve(proposal.sources.size());
                sourceOffsets.reserve(proposal.sources.size());
                bindings.reserve(proposal.sources.size());

                // Resolve each source before applying the group.
                std::size_t mergedSourceCount = 0;
                for(const BackendSourceRef source : proposal.sources)
                {
                    auto record = std::find_if(
                        sources_.begin(),
                        sources_.end(),
                        [source](const auto &candidate)
                        {
                            return candidate.id == source && candidate.reported;
                        });
                    if(record == sources_.end())
                    {
                        return failure(StatusCode::NotFound);
                    }

                    SourceLocation location{};
                    if(!locateSource(state, *record, location))
                    {
                        return failure(StatusCode::NotFound);
                    }

                    const Types::DeviceInfo &device = state.devices[location.deviceIndex];
                    const Types::DeviceId deviceId = device.id;
                    groupMembers.push_back(deviceId);
                    auto selected = std::find(devices.begin(), devices.end(), deviceId);
                    if(selected == devices.end())
                    {
                        sourceOffsets.push_back(devices.empty() ? 0 : mergedSourceCount);
                        devices.push_back(deviceId);
                        mergedSourceCount += device.sources.size();
                    }
                }

                if(auto result = prioritizeExistingGroupIdentity(state, proposal.key, devices, sourceOffsets, groupMembers); !result.ok())
                {
                    return result;
                }

                // Preserve every source index across the merge, including ungrouped sources on those devices.
                for(DecoderSourceRecord &record : sources_)
                {
                    if(!record.reported)
                    {
                        continue;
                    }

                    const Types::DeviceId currentDevice = state.resolveDeviceId(record.device);
                    const auto selected = std::find(devices.begin(), devices.end(), currentDevice);
                    if(selected == devices.end())
                    {
                        continue;
                    }

                    const std::size_t deviceIndex = state.findDeviceIndex(currentDevice);
                    if(deviceIndex == state.devices.size() || record.sourceIndex >= state.devices[deviceIndex].sources.size())
                    {
                        continue;
                    }

                    const std::size_t selectedIndex = static_cast<std::size_t>(selected - devices.begin());
                    bindings.push_back({&record, sourceOffsets[selectedIndex] + record.sourceIndex});
                }

                // Merge devices in proposal order, keeping the first ID.
                const Status groupStatus = writer.groupDevices(groupMembers, proposal.key, proposal.confidence);
                if(!groupStatus.ok())
                {
                    return OperationResult::failure(groupStatus);
                }
                deviceMetadataDirty_ = true;

                const Types::DeviceId target = state.resolveDeviceId(groupMembers.front());
                for(const GroupedSourceBinding &binding : bindings)
                {
                    binding.record->device = target;
                    binding.record->sourceIndex = binding.mergedSourceIndex;
                }
                refreshSourceBindings(state);
            }
        }
        return OperationResult::success();
    }

    void Internal::DecoderManager::refreshSourceBindings(SystemState &state)
    {
        // Refresh stable source references after reconnects and device grouping.
        for(DecoderSourceRecord &record : sources_)
        {
            SourceLocation location{};
            if(!locateSource(state, record, location))
            {
                continue;
            }

            const Types::DeviceInfo &device = state.devices[location.deviceIndex];
            const Types::SourceInfo &source = device.sources[location.sourceIndex];
            record.device = device.id;
            record.sourceIndex = location.sourceIndex;
            record.key = Internal::Helpers::sourceKey(device, source, location.sourceIndex);
        }
    }
} // namespace GameWIP::Input
