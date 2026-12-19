/// @file apply_values.cpp
/// @brief Publishes decoded values through Input's normal event path.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"
#include "input/internal/backend_writer.h"

#include <algorithm>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;
    } // namespace

    OperationResult Internal::DecoderManager::applyValues(SystemState &state)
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
                if(proposal.kind != DecoderProposal::Kind::ReportValue && proposal.kind != DecoderProposal::Kind::InvalidateValue)
                {
                    if(proposal.kind == DecoderProposal::Kind::MarkDiscontinuity)
                    {
                        state.pendingDiscontinuity = true;
                    }
                    continue;
                }

                const auto element = std::find_if(
                    entry->elements.begin(),
                    entry->elements.end(),
                    [&proposal](const auto &candidate)
                    {
                        return candidate.source == proposal.source && candidate.key == proposal.key;
                    });
                if(element == entry->elements.end())
                {
                    disableFailedDecoder(*entry, Types::DecoderFailureStage::Writer, Status(StatusCode::NotFound));
                    break;
                }

                const Types::ElementInfo *descriptor = state.findElement(element->element);
                if(descriptor == nullptr)
                {
                    disableFailedDecoder(*entry, Types::DecoderFailureStage::Writer, Status(StatusCode::NotFound));
                    break;
                }

                const Status reportStatus = proposal.kind == DecoderProposal::Kind::InvalidateValue
                                                ? writer.invalidate(element->element, proposal.timestamp, Types::EventCause::SourceChanged)
                                                : writer.report(
                                                      element->element,
                                                      proposal.value,
                                                      descriptor->reporting == Types::ReportingMode::Relative,
                                                      proposal.timestamp,
                                                      Types::EventCause::Reported,
                                                      false);
                if(!reportStatus.ok())
                {
                    disableFailedDecoder(*entry, Types::DecoderFailureStage::Writer, reportStatus);
                    break;
                }
            }
        }
        return OperationResult::success();
    }
} // namespace GameWIP::Input
