/// @file apply_suppressions.cpp
/// @brief Applies decoder-owned visibility changes for backend controls.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"

#include <algorithm>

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

    OperationResult Internal::DecoderManager::applySuppressions(SystemState &state)
    {
        // Release controls that disappeared from their backend sources.
        for(Entry &entry : entries_)
        {
            auto suppression = entry.nativeSuppressions.begin();
            while(suppression != entry.nativeSuppressions.end())
            {
                const auto descriptor = std::find_if(
                    elements_.begin(),
                    elements_.end(),
                    [&suppression](const DecoderElementRecord &candidate)
                    {
                        return candidate.id == suppression->element && candidate.reported;
                    });
                if(descriptor != elements_.end() && state.findElement(descriptor->element) != nullptr)
                {
                    suppression->inputElement = descriptor->element;
                    ++suppression;
                    continue;
                }

                const Status restoreStatus = state.restoreElement(suppression->inputElement);
                if(!restoreStatus.ok() && restoreStatus.code() != StatusCode::NotFound)
                {
                    return OperationResult::failure(restoreStatus);
                }
                suppression = entry.nativeSuppressions.erase(suppression);
            }
        }

        // Apply each decoder's idempotent suppression proposals.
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
                if(proposal.kind != DecoderProposal::Kind::SuppressElement && proposal.kind != DecoderProposal::Kind::RestoreElement)
                {
                    continue;
                }

                auto existing = std::find_if(
                    entry->nativeSuppressions.begin(),
                    entry->nativeSuppressions.end(),
                    [&proposal](const NativeElementSuppressionRecord &candidate)
                    {
                        return candidate.element == proposal.element;
                    });

                if(proposal.kind == DecoderProposal::Kind::RestoreElement)
                {
                    if(existing == entry->nativeSuppressions.end())
                    {
                        continue;
                    }

                    const Status restoreStatus = state.restoreElement(existing->inputElement);
                    if(!restoreStatus.ok() && restoreStatus.code() != StatusCode::NotFound)
                    {
                        return OperationResult::failure(restoreStatus);
                    }
                    entry->nativeSuppressions.erase(existing);
                    continue;
                }

                if(existing != entry->nativeSuppressions.end())
                {
                    if(proposal.observeValues && !existing->observeValues &&
                       state.pendingDecoderEvents.capacity() < state.configuration.eventCapacity)
                    {
                        state.pendingDecoderEvents.reserve(state.configuration.eventCapacity);
                    }
                    existing->observeValues = proposal.observeValues;
                    continue;
                }

                const auto descriptor = std::find_if(
                    elements_.begin(),
                    elements_.end(),
                    [&proposal](const DecoderElementRecord &candidate)
                    {
                        return candidate.id == proposal.element && candidate.reported;
                    });
                if(descriptor == elements_.end() || state.findElement(descriptor->element) == nullptr)
                {
                    return failure(StatusCode::NotFound);
                }

                entry->nativeSuppressions.reserve(entry->nativeSuppressions.size() + 1);
                if(proposal.observeValues && state.pendingDecoderEvents.capacity() < state.configuration.eventCapacity)
                {
                    state.pendingDecoderEvents.reserve(state.configuration.eventCapacity);
                }
                const Status suppressStatus = state.suppressElement(descriptor->element);
                if(!suppressStatus.ok())
                {
                    return OperationResult::failure(suppressStatus);
                }
                entry->nativeSuppressions.push_back({proposal.element, descriptor->element, proposal.observeValues});
            }
        }

        return OperationResult::success();
    }
} // namespace GameWIP::Input
