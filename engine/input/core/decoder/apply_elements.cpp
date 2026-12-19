/// @file apply_elements.cpp
/// @brief Applies decoded element descriptors.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"
#include "input/internal/backend_writer.h"
#include "input/internal/helpers/backend_writer_helpers.h"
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
                    // Resolve the reporting source.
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

                    // Resolve its logical device and source slot.
                    const Types::DeviceId deviceId = state.resolveDeviceId(source->device);
                    const std::string sourceKey =
                        source->descriptor.persistentKey.empty() ? std::to_string(source->id.value) : source->descriptor.persistentKey;
                    const std::string persistentKey = proposal.persistentKey.empty()
                                                          ? Internal::Helpers::sourceElementKey(sourceKey, proposal.key)
                                                          : Internal::Helpers::sharedDecoderElementKey(proposal.persistentKey);

                    const std::size_t deviceIndex = state.findDeviceIndex(deviceId);
                    if(deviceIndex == state.devices.size() || source->sourceIndex >= state.devices[deviceIndex].sources.size())
                    {
                        return failure(StatusCode::NotFound);
                    }

                    Types::DeviceInfo &device = state.devices[deviceIndex];
                    const Types::SourceInfo &sourceInfo = device.sources[source->sourceIndex];
                    if(sourceInfo.backend != source->descriptor.backend || sourceInfo.persistentKey != source->descriptor.persistentKey)
                    {
                        return failure(StatusCode::NotFound);
                    }

                    Types::ElementInfo element{
                        .name = proposal.name,
                        .persistentKey = persistentKey,
                        .identity = proposal.identity,
                        .categories = proposal.controlCategories,
                        .controlKind = proposal.controlKind,
                        .kind = proposal.valueKind,
                        .reporting = proposal.reporting,
                        .components = proposal.components,
                        .authoritativeBackend = source->descriptor.backend,
                        .provenance = Types::ValueProvenance::DecoderAuthored,
                        .decoder = entry->token,
                    };
                    // Shared decoder keys do not identify their source after devices are grouped.
                    const bool requiresSourceBinding = !Internal::Helpers::elementKeyBelongsToSource(element, sourceInfo);
                    const auto existingElement = std::find_if(
                        device.elements.begin(),
                        device.elements.end(),
                        [&persistentKey](const Types::ElementInfo &candidate)
                        {
                            return candidate.persistentKey == persistentKey;
                        });
                    bool sourceAlreadyBound = false;
                    if(requiresSourceBinding && existingElement != device.elements.end())
                    {
                        sourceAlreadyBound = std::any_of(
                            state.elementSourceBindings.begin(),
                            state.elementSourceBindings.end(),
                            [&device, &source, &existingElement](const Internal::SystemState::ElementSourceBinding &binding)
                            {
                                return binding.device == device.id && binding.element == existingElement->id &&
                                       binding.sourceIndex == source->sourceIndex;
                            });
                    }

                    // Reserve source-binding storage before publishing the element.
                    if(requiresSourceBinding && !sourceAlreadyBound)
                    {
                        state.elementSourceBindings.reserve(state.elementSourceBindings.size() + 1);
                    }

                    // Publish the element and bind its source.
                    const auto registration = writer.registerElement(deviceId, element);
                    if(!registration.ok())
                    {
                        return OperationResult::failure(registration.status());
                    }

                    const Types::ElementId elementId = state.resolveElementId(registration.value());
                    if(requiresSourceBinding)
                    {
                        const bool sourceBound = std::any_of(
                            state.elementSourceBindings.begin(),
                            state.elementSourceBindings.end(),
                            [&device, &elementId, &source](const Internal::SystemState::ElementSourceBinding &binding)
                            {
                                return binding.device == device.id && binding.element == elementId && binding.sourceIndex == source->sourceIndex;
                            });
                        if(!sourceBound)
                        {
                            state.elementSourceBindings.push_back({
                                .element = elementId,
                                .device = device.id,
                                .sourceIndex = source->sourceIndex,
                            });
                        }
                    }

                    // Update decoder proposal ownership.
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
                    // Resolve the decoder proposal.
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
                    // Preserve elements with other proposal references.
                    const bool retainedByAnotherProposal = std::any_of(
                        entry->elements.begin(),
                        entry->elements.end(),
                        [&state, existing, elementId](const DecodedElementRecord &candidate)
                        {
                            return &candidate != &*existing && state.resolveElementId(candidate.element) == elementId;
                        });

                    // Check whether this source has another proposal for the same element.
                    const bool retainedBySameSource = std::any_of(
                        entry->elements.begin(),
                        entry->elements.end(),
                        [&state, existing, elementId](const DecodedElementRecord &candidate)
                        {
                            return &candidate != &*existing && candidate.source == existing->source &&
                                   state.resolveElementId(candidate.element) == elementId;
                        });

                    // Release the source binding after its final proposal.
                    if(!retainedBySameSource)
                    {
                        const auto source = std::find_if(
                            sources_.begin(),
                            sources_.end(),
                            [&proposal](const auto &candidate)
                            {
                                return candidate.id == proposal.source && candidate.reported;
                            });
                        if(source != sources_.end())
                        {
                            const Types::DeviceId deviceId = state.resolveDeviceId(source->device);
                            state.elementSourceBindings.erase(
                                std::remove_if(
                                    state.elementSourceBindings.begin(),
                                    state.elementSourceBindings.end(),
                                    [elementId, deviceId, source](const Internal::SystemState::ElementSourceBinding &binding)
                                    {
                                        return binding.element == elementId && binding.device == deviceId &&
                                               binding.sourceIndex == source->sourceIndex;
                                    }),
                                state.elementSourceBindings.end());
                        }
                    }

                    // Remove the element after its final proposal.
                    if(!retainedByAnotherProposal)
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
