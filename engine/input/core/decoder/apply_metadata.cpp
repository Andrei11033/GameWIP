/// @file apply_metadata.cpp
/// @brief Applies decoder labels and capability categories to logical devices.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"

#include "input/internal/helpers/backend_writer_helpers.h"

#include <algorithm>
#include <limits>
#include <new>
#include <vector>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using Status = GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        struct DeviceMetadataUpdate
        {
            std::size_t deviceIndex = 0;
            std::string displayName{};
            Types::DeviceCategory categories = Types::DeviceCategory::None;
        };

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(Status(code));
        }

    } // namespace

    OperationResult Internal::DecoderManager::applyDeviceMetadata(SystemState &state)
    {
        try
        {
            // Drop contributions whose backend source is no longer reported.
            for(Entry &entry : entries_)
            {
                for(auto record = entry.deviceMetadata.begin(); record != entry.deviceMetadata.end();)
                {
                    const auto source = std::find_if(
                        sources_.begin(),
                        sources_.end(),
                        [&record](const DecoderSourceRecord &candidate)
                        {
                            return candidate.id == record->source && candidate.reported;
                        });
                    if(source != sources_.end())
                    {
                        ++record;
                        continue;
                    }

                    record = entry.deviceMetadata.erase(record);
                    deviceMetadataDirty_ = true;
                }
            }

            // Retain or clear each decoder's contribution for the referenced source.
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
                    if(proposal.kind != DecoderProposal::Kind::SetDeviceMetadata)
                    {
                        continue;
                    }

                    const auto source = std::find_if(
                        sources_.begin(),
                        sources_.end(),
                        [&proposal](const DecoderSourceRecord &candidate)
                        {
                            return candidate.id == proposal.source && candidate.reported;
                        });
                    if(source == sources_.end())
                    {
                        return failure(StatusCode::NotFound);
                    }

                    const auto existing = std::find_if(
                        entry->deviceMetadata.begin(),
                        entry->deviceMetadata.end(),
                        [&proposal](const Entry::DeviceMetadataRecord &candidate)
                        {
                            return candidate.source == proposal.source;
                        });
                    if(proposal.displayName.empty() && proposal.categories == Types::DeviceCategory::None)
                    {
                        if(existing != entry->deviceMetadata.end())
                        {
                            entry->deviceMetadata.erase(existing);
                            deviceMetadataDirty_ = true;
                        }
                        continue;
                    }

                    if(existing != entry->deviceMetadata.end())
                    {
                        if(existing->displayName == proposal.displayName && existing->categories == proposal.categories)
                        {
                            continue;
                        }

                        existing->displayName = proposal.displayName;
                        existing->categories = proposal.categories;
                        deviceMetadataDirty_ = true;
                        continue;
                    }

                    entry->deviceMetadata.push_back({
                        .source = proposal.source,
                        .displayName = proposal.displayName,
                        .categories = proposal.categories,
                    });
                    deviceMetadataDirty_ = true;
                }
            }

            if(!deviceMetadataDirty_)
            {
                return OperationResult::success();
            }

            // Compute final metadata in source order, then decoder registration order.
            std::vector<DeviceMetadataUpdate> updates{};
            updates.reserve(state.devices.size());
            for(std::size_t deviceIndex = 0; deviceIndex < state.devices.size(); ++deviceIndex)
            {
                const Types::DeviceInfo &device = state.devices[deviceIndex];
                Types::DeviceCategory categories = Internal::Helpers::sourceCategories(device.sources);
                std::string displayName{};

                for(std::size_t sourceIndex = 0; sourceIndex < device.sources.size(); ++sourceIndex)
                {
                    const auto source = std::find_if(
                        sources_.begin(),
                        sources_.end(),
                        [&state, &device, sourceIndex](const DecoderSourceRecord &candidate)
                        {
                            return candidate.reported && state.resolveDeviceId(candidate.device) == device.id && candidate.sourceIndex == sourceIndex;
                        });
                    if(source == sources_.end())
                    {
                        continue;
                    }

                    for(const Entry &entry : entries_)
                    {
                        if(!entry.enabled)
                        {
                            continue;
                        }

                        const auto metadata = std::find_if(
                            entry.deviceMetadata.begin(),
                            entry.deviceMetadata.end(),
                            [&source](const Entry::DeviceMetadataRecord &candidate)
                            {
                                return candidate.source == source->id;
                            });
                        if(metadata == entry.deviceMetadata.end())
                        {
                            continue;
                        }

                        categories |= metadata->categories;
                        if(displayName.empty() && !metadata->displayName.empty())
                        {
                            displayName = metadata->displayName;
                        }
                    }
                }

                if(device.categories != categories || device.displayName != displayName)
                {
                    updates.push_back({
                        .deviceIndex = deviceIndex,
                        .displayName = std::move(displayName),
                        .categories = categories,
                    });
                }
            }

            // Commit only after all replacement labels have been allocated.
            if(updates.size() > std::numeric_limits<std::uint64_t>::max() - state.deviceRevision)
            {
                return failure(StatusCode::SizeLimitExceeded);
            }

            for(DeviceMetadataUpdate &update : updates)
            {
                Types::DeviceInfo &device = state.devices[update.deviceIndex];
                const std::uint64_t revision = ++state.deviceRevision;
                device.displayName.swap(update.displayName);
                device.categories = update.categories;
                device.descriptorRevision = revision;
                state.appendEvent({
                    .kind = Types::EventKind::DeviceChanged,
                    .cause = Types::EventCause::SourceChanged,
                    .data = Types::DeviceEvent{device.id, revision},
                });
            }

            deviceMetadataDirty_ = false;
            return OperationResult::success();
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }
    }
} // namespace GameWIP::Input
