/// @file apply.cpp
/// @brief Validates and applies decoder proposals through Input's writer.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"
#include "input/internal/backend_writer.h"

#include <algorithm>
#include <new>
#include <vector>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(Status(code));
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Proposal application
    /// ------------------------------------------------------------

    OperationResult Internal::DecoderManager::apply(SystemState &state) noexcept
    {
        try
        {
            if(proposalBatches_.empty())
            {
                if(auto result = applyDeviceMetadata(state); !result.ok())
                {
                    return result;
                }
                if(auto result = applyStandardIds(state); !result.ok())
                {
                    return result;
                }
                return applySuppressions(state);
            }

            // Return request failures when another proposal prevents their dispatch.
            const auto rejectFeatureRequests = [this](const Status &status)
            {
                for(const DecoderProposalBatch &batch : proposalBatches_)
                {
                    const auto entry = std::find_if(
                        entries_.begin(),
                        entries_.end(),
                        [&batch](const Entry &candidate)
                        {
                            return candidate.id == batch.decoderId;
                        });
                    if(entry == entries_.end() || !entry->options.featureReports)
                    {
                        continue;
                    }

                    for(const DecoderProposal &proposal : batch.proposals)
                    {
                        if(proposal.kind == DecoderProposal::Kind::RequestFeatureReport)
                        {
                            entry->completedFeatureReports.push_back({
                                .source = proposal.source,
                                .requestId = proposal.requestId,
                                .status = status,
                            });
                        }
                    }
                }
            };

            // Merge device sources before adding controls to their final device.
            if(auto result = applyGroups(state); !result.ok())
            {
                rejectFeatureRequests(result.status());
                return result;
            }
            refreshSourceBindings(state);

            // Apply labels and capabilities after grouping resolves final logical devices.
            if(auto result = applyDeviceMetadata(state); !result.ok())
            {
                rejectFeatureRequests(result.status());
                return result;
            }

            // Publish decoded descriptors before values that refer to them.
            if(auto result = applyElements(state); !result.ok())
            {
                rejectFeatureRequests(result.status());
                return result;
            }
            if(auto result = applyStandardIds(state); !result.ok())
            {
                rejectFeatureRequests(result.status());
                return result;
            }
            if(auto result = applySuppressions(state); !result.ok())
            {
                rejectFeatureRequests(result.status());
                return result;
            }
            if(auto result = applyValues(state); !result.ok())
            {
                rejectFeatureRequests(result.status());
                return result;
            }
            return applyFeatureRequests(state);
        }
        catch(const std::bad_alloc &)
        {
            return failure(StatusCode::OutOfMemory);
        }
    }

    /// ------------------------------------------------------------
    /// Failed decoder cleanup
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status Internal::DecoderManager::cleanupFailedDecoders(SystemState &state) noexcept
    {
        BackendWriter writer{state};
        std::vector<Types::DeviceId> standardIdDevices{};
        try
        {
            standardIdDevices.reserve(state.devices.size());
        }
        catch(const std::bad_alloc &)
        {
            return Status(StatusCode::OutOfMemory);
        }
        for(Entry &entry : entries_)
        {
            if(!entry.cleanupPending)
            {
                continue;
            }

            for(const DecodedElementRecord &element : entry.elements)
            {
                const Status removeStatus = writer.removeElement(element.element, Types::EventCause::SourceChanged);
                if(!removeStatus.ok() && removeStatus.code() != StatusCode::NotFound)
                {
                    return removeStatus;
                }
            }

            for(const NativeElementSuppressionRecord &suppression : entry.nativeSuppressions)
            {
                const Status restoreStatus = state.restoreElement(suppression.inputElement);
                if(!restoreStatus.ok() && restoreStatus.code() != StatusCode::NotFound)
                {
                    return restoreStatus;
                }
            }

            entry.elements.clear();
            entry.nativeSuppressions.clear();
            if(!entry.deviceMetadata.empty())
            {
                entry.deviceMetadata.clear();
                deviceMetadataDirty_ = true;
            }

            for(const Entry::StandardIdRecord &binding : entry.standardIds)
            {
                const auto descriptor = std::find_if(
                    elements_.begin(),
                    elements_.end(),
                    [&binding](const DecoderElementRecord &candidate)
                    {
                        return candidate.id == binding.element;
                    });
                Types::ElementInfo *element = descriptor == elements_.end() ? nullptr : state.findElement(descriptor->element);
                bool retainedByAnotherDecoder = false;
                if(element != nullptr)
                {
                    for(const Entry &candidate : entries_)
                    {
                        if(&candidate == &entry)
                        {
                            continue;
                        }

                        for(const Entry::StandardIdRecord &other : candidate.standardIds)
                        {
                            if(other.standard != binding.standard)
                            {
                                continue;
                            }

                            const auto otherDescriptor = std::find_if(
                                elements_.begin(),
                                elements_.end(),
                                [&other](const DecoderElementRecord &record)
                                {
                                    return record.id == other.element;
                                });
                            if(otherDescriptor != elements_.end() && otherDescriptor->reported && otherDescriptor->element == element->id)
                            {
                                retainedByAnotherDecoder = true;
                                break;
                            }
                        }
                        if(retainedByAnotherDecoder)
                        {
                            break;
                        }
                    }
                }
                if(element != nullptr && element->identity.standard == binding.standard && !retainedByAnotherDecoder)
                {
                    const std::size_t deviceIndex = state.findDeviceIndex(element->id.device);
                    if(deviceIndex == state.devices.size())
                    {
                        return Status(StatusCode::NotFound);
                    }
                    Types::DeviceInfo &device = state.devices[deviceIndex];
                    element->identity.standard.reset();
                    if(std::find(standardIdDevices.begin(), standardIdDevices.end(), device.id) == standardIdDevices.end())
                    {
                        standardIdDevices.push_back(device.id);
                    }
                }
            }
            entry.standardIds.clear();
            entry.cleanupPending = false;
        }

        for(const Types::DeviceId deviceId : standardIdDevices)
        {
            const std::size_t deviceIndex = state.findDeviceIndex(deviceId);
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

        if(deviceMetadataDirty_)
        {
            const auto metadataResult = applyDeviceMetadata(state);
            if(!metadataResult.ok())
            {
                return metadataResult.status();
            }
        }
        return {};
    }
} // namespace GameWIP::Input
