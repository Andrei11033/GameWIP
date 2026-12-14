/// @file apply_elements.cpp
/// @brief Applies decoded element descriptors.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"
#include "input/internal/backend_writer.h"
#include "input/internal/helpers/decoder_helpers.h"

#include <algorithm>
#include <string>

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

    OperationResult Internal::DecoderManager::applyElements(SystemState &state)
    {
        BackendWriter writer{state};

        for(const DecoderProposalBatch &batch : proposalBatches_)
        {
            const auto entry = std::find_if(
                entries_.begin(),
                entries_.end(),
                [&batch](const Entry &candidate)
                {
                    return candidate.id == batch.decoderId;
                });
            if(entry == entries_.end())
            {
                continue;
            }

            for(const DecoderProposal &proposal : batch.proposals)
            {
                if(proposal.kind == DecoderProposal::Kind::AddElement)
                {
                    const auto source = std::find_if(
                        sources_.begin(),
                        sources_.end(),
                        [&proposal](const auto &candidate)
                        {
                            return candidate.id == proposal.source && candidate.reported;
                        });
                    if(source == sources_.end())
                    {
                        return failure(StatusCode::NotFound);
                    }

                    const Types::DeviceId deviceId = state.resolveDeviceId(source->device);
                    const std::string sourceKey =
                        source->descriptor.persistentKey.empty() ? std::to_string(source->id.value) : source->descriptor.persistentKey;
                    const std::string persistentKey = proposal.persistentKey.empty()
                                                          ? Internal::Helpers::sourceElementKey(sourceKey, proposal.key)
                                                          : Internal::Helpers::sharedDecoderElementKey(proposal.persistentKey);
                    Types::ElementInfo element{
                        .name = proposal.name,
                        .persistentKey = persistentKey,
                        .identity = proposal.identity,
                        .categories = proposal.controlCategories,
                        .kind = proposal.valueKind,
                        .reporting = proposal.reporting,
                        .components = proposal.components,
                        .authoritativeBackend = source->descriptor.backend,
                        .provenance = Types::ValueProvenance::DecoderAuthored,
                        .decoder = entry->token,
                    };

                    const auto registration = writer.registerElement(deviceId, element);
                    if(!registration.ok())
                    {
                        return OperationResult::failure(registration.status());
                    }

                    const auto existing = std::find_if(
                        entry->elements.begin(),
                        entry->elements.end(),
                        [&proposal](const auto &candidate)
                        {
                            return candidate.source == proposal.source && candidate.key == proposal.key;
                        });
                    if(existing == entry->elements.end())
                    {
                        entry->elements.push_back({proposal.key, proposal.source, registration.value()});
                    }
                    else
                    {
                        existing->element = registration.value();
                    }
                }
                else if(proposal.kind == DecoderProposal::Kind::RemoveElement)
                {
                    const auto existing = std::find_if(
                        entry->elements.begin(),
                        entry->elements.end(),
                        [&proposal](const auto &candidate)
                        {
                            return candidate.source == proposal.source && candidate.key == proposal.key;
                        });
                    if(existing == entry->elements.end())
                    {
                        continue;
                    }

                    const Types::ElementId elementId = state.resolveElementId(existing->element);
                    const bool retainedByAnotherSource = std::any_of(
                        entry->elements.begin(),
                        entry->elements.end(),
                        [&state, existing, elementId](const DecodedElementRecord &candidate)
                        {
                            return &candidate != &*existing && state.resolveElementId(candidate.element) == elementId;
                        });
                    if(!retainedByAnotherSource)
                    {
                        const Status removeStatus = writer.removeElement(elementId, Types::EventCause::SourceChanged);
                        if(!removeStatus.ok() && removeStatus.code() != StatusCode::NotFound)
                        {
                            return OperationResult::failure(removeStatus);
                        }
                    }
                    entry->elements.erase(existing);
                }
            }
        }
        return OperationResult::success();
    }
} // namespace GameWIP::Input
