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
        using Status = GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(Status(code));
        }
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
                if(proposal.kind != DecoderProposal::Kind::ReportValue)
                {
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
                    return failure(StatusCode::NotFound);
                }

                const Types::ElementInfo *descriptor = state.findElement(element->element);
                if(descriptor == nullptr)
                {
                    return failure(StatusCode::NotFound);
                }

                const Status reportStatus = writer.report(
                    element->element,
                    proposal.value,
                    descriptor->reporting == Types::ReportingMode::Relative,
                    proposal.timestamp,
                    Types::EventCause::Reported,
                    false);
                if(!reportStatus.ok())
                {
                    return OperationResult::failure(reportStatus);
                }
            }
        }
        return OperationResult::success();
    }
} // namespace GameWIP::Input
