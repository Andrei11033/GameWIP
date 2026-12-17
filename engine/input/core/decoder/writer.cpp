/// @file writer.cpp
/// @brief Collects decoder proposals for one backend batch.
#include "input/decoder.h"
#include "input/internal/decoder_state.h"
#include "input/internal/helpers/element_descriptor.h"
#include "input/internal/value.h"
#include "unicode/unicode.h"

#include <new>
#include <string>
#include <utility>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using RequestResult = GameWIP::Status::Types::Result<std::uint64_t>;
        using GameWIP::Status::Types::Status;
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

        [[nodiscard]] OperationResult appendProposal(Internal::DecoderWriterState &state, Internal::DecoderProposal proposal) noexcept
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
                const bool changesStandardId = proposal.kind == Internal::DecoderProposal::Kind::SetStandardId;
                state.proposals->push_back(std::move(proposal));
                if(changesStandardId && state.standardIdsDirty != nullptr)
                {
                    *state.standardIdsDirty = true;
                }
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
        if(state_ == nullptr || localDeviceKey.empty() || localDeviceKey.contains('\0') || sources.size() < 2 ||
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

    GameWIP::Status::Types::Result<void> DecoderWriter::setDeviceMetadata(BackendSourceRef source, const DeviceMetadataView &metadata) noexcept
    {
        constexpr std::uint32_t knownCategories =
            static_cast<std::uint32_t>(Types::DeviceCategory::Keyboard) | static_cast<std::uint32_t>(Types::DeviceCategory::Mouse) |
            static_cast<std::uint32_t>(Types::DeviceCategory::Pointer) | static_cast<std::uint32_t>(Types::DeviceCategory::GameController) |
            static_cast<std::uint32_t>(Types::DeviceCategory::TouchSurface) | static_cast<std::uint32_t>(Types::DeviceCategory::Sensor) |
            static_cast<std::uint32_t>(Types::DeviceCategory::Pen);
        const std::uint32_t categoryBits = static_cast<std::uint32_t>(metadata.categories);
        if(state_ == nullptr || !source.isValid() || metadata.displayName.contains('\0') || (categoryBits & ~knownCategories) != 0)
        {
            return failure(StatusCode::InvalidArgument);
        }
        if(GameWIP::Unicode::Utf8::validate(metadata.displayName).outcome != GameWIP::Unicode::Types::ValidationOutcome::Valid)
        {
            return failure(StatusCode::EncodingFailed);
        }

        try
        {
            Internal::DecoderProposal proposal{};
            proposal.kind = Internal::DecoderProposal::Kind::SetDeviceMetadata;
            proposal.source = source;
            proposal.displayName.assign(metadata.displayName);
            proposal.categories = metadata.categories;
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
        const DecodedElementDescriptor &descriptor) noexcept
    {
        if(state_ == nullptr || !source.isValid() || localKey.empty() || localKey.contains('\0') ||
           !Types::validControlCategories(descriptor.categories) || !Types::validControlKind(descriptor.controlKind) ||
           !Internal::Helpers::validElementDescriptor(
               descriptor.name,
               descriptor.identity,
               descriptor.kind,
               descriptor.reporting,
               descriptor.components))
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
            if(!descriptor.persistentKey.empty())
            {
                proposal.persistentKey = qualifiedKey(state_->decoderId, descriptor.persistentKey);
            }
            proposal.identity = descriptor.identity;
            proposal.controlCategories = descriptor.categories;
            proposal.controlKind = descriptor.controlKind;
            proposal.valueKind = descriptor.kind;
            proposal.reporting = descriptor.reporting;
            proposal.components.assign(descriptor.components.begin(), descriptor.components.end());
            return appendProposal(*state_, std::move(proposal));
        }
        catch(const std::bad_alloc &)
        {
            return abortBatch(state_, StatusCode::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<void> DecoderWriter::removeElement(BackendSourceRef source, std::string_view localKey) noexcept
    {
        if(state_ == nullptr || !source.isValid() || localKey.empty() || localKey.contains('\0'))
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

    GameWIP::Status::Types::Result<void> DecoderWriter::suppressElement(BackendElementRef element, bool observeValues) noexcept
    {
        if(state_ == nullptr || !element.isValid())
        {
            return failure(StatusCode::InvalidArgument);
        }

        Internal::DecoderProposal proposal{};
        proposal.kind = Internal::DecoderProposal::Kind::SuppressElement;
        proposal.element = element;
        proposal.observeValues = observeValues;
        return appendProposal(*state_, std::move(proposal));
    }

    GameWIP::Status::Types::Result<void> DecoderWriter::restoreElement(BackendElementRef element) noexcept
    {
        if(state_ == nullptr || !element.isValid())
        {
            return failure(StatusCode::InvalidArgument);
        }

        Internal::DecoderProposal proposal{};
        proposal.kind = Internal::DecoderProposal::Kind::RestoreElement;
        proposal.element = element;
        return appendProposal(*state_, std::move(proposal));
    }

    GameWIP::Status::Types::Result<void> DecoderWriter::setStandardId(BackendElementRef element, std::optional<Types::StandardId> standard) noexcept
    {
        if(state_ == nullptr || !element.isValid() || (standard.has_value() && !standard->isValid()))
        {
            return failure(StatusCode::InvalidArgument);
        }

        Internal::DecoderProposal proposal{};
        proposal.kind = Internal::DecoderProposal::Kind::SetStandardId;
        proposal.element = element;
        proposal.standard = standard;
        return appendProposal(*state_, std::move(proposal));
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
        if(state_ == nullptr || !source.isValid() || localElementKey.empty() || localElementKey.contains('\0') ||
           Internal::valueKind(value) == Types::ValueKind::None)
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

    GameWIP::Status::Types::Result<void> DecoderWriter::invalidate(
        BackendSourceRef source,
        std::string_view localElementKey,
        Types::Timestamp timestamp) noexcept
    {
        if(state_ == nullptr || !source.isValid() || localElementKey.empty() || localElementKey.contains('\0'))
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
            proposal.kind = Internal::DecoderProposal::Kind::InvalidateValue;
            proposal.source = source;
            proposal.key = qualifiedKey(state_->decoderId, localElementKey);
            proposal.timestamp = timestamp;
            return appendProposal(*state_, std::move(proposal));
        }
        catch(const std::bad_alloc &)
        {
            return abortBatch(state_, StatusCode::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Result<void> DecoderWriter::markDiscontinuity() noexcept
    {
        if(state_ == nullptr)
        {
            return failure(StatusCode::NotOpen);
        }
        if(state_->immediate)
        {
            return failure(StatusCode::Unsupported);
        }

        Internal::DecoderProposal proposal{};
        proposal.kind = Internal::DecoderProposal::Kind::MarkDiscontinuity;
        return appendProposal(*state_, std::move(proposal));
    }

    GameWIP::Status::Types::Result<std::uint64_t> DecoderWriter::requestFeatureReport(BackendSourceRef source, std::uint8_t reportId) noexcept
    {
        if(state_ == nullptr || !source.isValid())
        {
            return RequestResult::failure(Status(StatusCode::InvalidArgument));
        }
        if(!state_->featureReportsEnabled)
        {
            return RequestResult::failure(Status(StatusCode::Unsupported));
        }
        if(state_->outstandingFeatureRequests == nullptr || state_->nextFeatureRequestId == nullptr)
        {
            return RequestResult::failure(Status(StatusCode::NotOpen));
        }
        if(*state_->outstandingFeatureRequests >= state_->maximumPendingFeatureRequests)
        {
            return RequestResult::failure(Status(StatusCode::ResourceBusy));
        }
        if(*state_->nextFeatureRequestId == 0)
        {
            return RequestResult::failure(Status(StatusCode::SizeLimitExceeded));
        }

        Internal::DecoderProposal proposal{};
        proposal.kind = Internal::DecoderProposal::Kind::RequestFeatureReport;
        proposal.source = source;
        proposal.requestId = *state_->nextFeatureRequestId;
        proposal.reportId = reportId;
        const std::uint64_t requestId = proposal.requestId;
        const auto result = appendProposal(*state_, std::move(proposal));
        if(!result.ok())
        {
            return RequestResult::failure(result.status());
        }

        ++*state_->nextFeatureRequestId;
        ++*state_->outstandingFeatureRequests;
        return RequestResult::success(requestId);
    }
} // namespace GameWIP::Input
