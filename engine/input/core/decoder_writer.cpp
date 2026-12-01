/// @file decoder_writer.cpp
/// @brief Collects decoder proposals for one backend batch.
#include "input/decoder.h"
#include "input/internal/decoder_state.h"
#include "input/internal/helpers/element_descriptor.h"
#include "input/internal/value.h"

#include <new>
#include <string>
#include <utility>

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

        [[nodiscard]] OperationResult abortBatch(Internal::DecoderWriterState *state, StatusCode code) noexcept
        {
            if(state != nullptr && state->failure.ok())
            {
                state->failure = Status(code);
            }
            return failure(code);
        }

        [[nodiscard]] std::string qualifiedKey(std::string_view decoderId, std::string_view localKey)
        {
            std::string key;
            key.reserve(decoderId.size() + localKey.size() + 24);
            key.append(std::to_string(decoderId.size()));
            key.push_back(':');
            key.append(decoderId);
            key.append(localKey);
            return key;
        }

        [[nodiscard]] OperationResult appendProposal(
            Internal::DecoderWriterState &state,
            Internal::DecoderProposal proposal) noexcept
        {
            if(state.proposals == nullptr)
            {
                return failure(StatusCode::NotOpen);
            }
            if(!state.failure.ok())
            {
                return OperationResult::failure(state.failure);
            }
            if(state.proposals->size() >= state.maximumProposals)
            {
                return abortBatch(&state, StatusCode::SizeLimitExceeded);
            }

            try
            {
                state.proposals->push_back(std::move(proposal));
                return OperationResult::success();
            }
            catch(const std::bad_alloc &)
            {
                return abortBatch(&state, StatusCode::OutOfMemory);
            }
        }
    } // namespace

    DecoderWriter::DecoderWriter(Internal::DecoderWriterState &state) noexcept
        : state_(&state)
    {
    }

    /// ------------------------------------------------------------
    /// Device grouping and decoded controls
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> DecoderWriter::groupSources(
        std::string_view localDeviceKey,
        std::span<const BackendSourceRef> sources,
        Types::IdentityConfidence confidence) noexcept
    {
        if(state_ == nullptr || localDeviceKey.empty() || localDeviceKey.find('\0') != std::string_view::npos || sources.size() < 2 ||
           confidence != Types::IdentityConfidence::DeviceUnique)
        {
            return failure(StatusCode::InvalidArgument);
        }

        for(std::size_t index = 0; index < sources.size(); ++index)
        {
            if(!sources[index].isValid())
            {
                return failure(StatusCode::InvalidArgument);
            }
            for(std::size_t previous = 0; previous < index; ++previous)
            {
                if(sources[previous] == sources[index])
                {
                    return failure(StatusCode::InvalidArgument);
                }
            }
        }

        try
        {
            Internal::DecoderProposal proposal{};
            proposal.kind = Internal::DecoderProposal::Kind::GroupSources;
            proposal.key = qualifiedKey(state_->decoderId, localDeviceKey);
            proposal.sources.assign(sources.begin(), sources.end());
            proposal.confidence = confidence;
            return appendProposal(*state_, std::move(proposal));
        }
        catch(const std::bad_alloc &)
        {
            return abortBatch(state_, StatusCode::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<void> DecoderWriter::addElement(
        BackendSourceRef source,
        std::string_view localKey,
        const ElementDescriptorView &descriptor) noexcept
    {
        if(state_ == nullptr || !source.isValid() || localKey.empty() || localKey.find('\0') != std::string_view::npos ||
           !Internal::Helpers::validElementDescriptor(
               descriptor.name, descriptor.identity, descriptor.kind, descriptor.reporting, descriptor.components))
        {
            return failure(StatusCode::InvalidArgument);
        }

        try
        {
            Internal::DecoderProposal proposal{};
            proposal.kind = Internal::DecoderProposal::Kind::AddElement;
            proposal.source = source;
            proposal.key = qualifiedKey(state_->decoderId, localKey);
            proposal.name = descriptor.name;
            proposal.persistentKey = descriptor.persistentKey.empty()
                                         ? proposal.key
                                         : qualifiedKey(state_->decoderId, descriptor.persistentKey);
            proposal.identity = descriptor.identity;
            proposal.valueKind = descriptor.kind;
            proposal.reporting = descriptor.reporting;
            proposal.provenance = descriptor.provenance;
            proposal.components.assign(descriptor.components.begin(), descriptor.components.end());
            return appendProposal(*state_, std::move(proposal));
        }
        catch(const std::bad_alloc &)
        {
            return abortBatch(state_, StatusCode::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<void> DecoderWriter::removeElement(
        BackendSourceRef source,
        std::string_view localKey) noexcept
    {
        if(state_ == nullptr || !source.isValid() || localKey.empty() || localKey.find('\0') != std::string_view::npos)
        {
            return failure(StatusCode::InvalidArgument);
        }

        try
        {
            Internal::DecoderProposal proposal{};
            proposal.kind = Internal::DecoderProposal::Kind::RemoveElement;
            proposal.source = source;
            proposal.key = qualifiedKey(state_->decoderId, localKey);
            return appendProposal(*state_, std::move(proposal));
        }
        catch(const std::bad_alloc &)
        {
            return abortBatch(state_, StatusCode::OutOfMemory);
        }
    }

    /// ------------------------------------------------------------
    /// Decoded value reports
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> DecoderWriter::report(
        BackendSourceRef source,
        std::string_view localElementKey,
        const Types::Value &value,
        Types::Timestamp timestamp) noexcept
    {
        if(state_ == nullptr || !source.isValid() || localElementKey.empty() ||
           localElementKey.find('\0') != std::string_view::npos || Internal::valueKind(value) == Types::ValueKind::None)
        {
            return failure(StatusCode::InvalidArgument);
        }
        if(state_->immediate)
        {
            return failure(StatusCode::Unsupported);
        }

        try
        {
            Internal::DecoderProposal proposal{};
            proposal.kind = Internal::DecoderProposal::Kind::ReportValue;
            proposal.source = source;
            proposal.key = qualifiedKey(state_->decoderId, localElementKey);
            proposal.value = value;
            proposal.timestamp = timestamp;
            return appendProposal(*state_, std::move(proposal));
        }
        catch(const std::bad_alloc &)
        {
            return abortBatch(state_, StatusCode::OutOfMemory);
        }
    }
} // namespace GameWIP::Input
