/// @file apply.cpp
/// @brief Validates and applies decoder proposals through Input's writer.
#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"
#include "input/internal/backend_writer.h"

#include <new>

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

    /// ------------------------------------------------------------
    /// Proposal application
    /// ------------------------------------------------------------

    OperationResult Internal::DecoderManager::apply(SystemState &state) noexcept
    {
        if(proposalBatches_.empty())
        {
            return OperationResult::success();
        }

        try
        {
            // Merge device sources before adding controls to their final device.
            if(auto result = applyGroups(state); !result.ok())
            {
                return result;
            }
            refreshSourceBindings(state);

            // Publish decoded descriptors before values that refer to them.
            if(auto result = applyElements(state); !result.ok())
            {
                return result;
            }
            return applyValues(state);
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

            entry.elements.clear();
            entry.cleanupPending = false;
        }
        return {};
    }
} // namespace GameWIP::Input
