/// @file decoder_state.h
/// @brief Private decoder batches and lifecycle state.
#pragma once

#include "input/decoder.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GameWIP::Input::Internal
{
    struct SystemState;

    struct DecoderProposal
    {
        // Proposal identity
        enum class Kind : std::uint8_t
        {
            GroupSources,
            AddElement,
            RemoveElement,
            ReportValue
        };

        Kind kind = Kind::GroupSources;
        std::string key{};
        std::string name{};
        std::string persistentKey{};

        // Referenced backend objects
        std::vector<BackendSourceRef> sources{};
        BackendSourceRef source{};

        // Decoded control description
        Types::IdentityConfidence confidence = Types::IdentityConfidence::None;
        Types::ControlIdentity identity{};
        Types::ValueKind valueKind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        Types::ValueProvenance provenance = Types::ValueProvenance::NativeDecoded;
        std::vector<Types::ComponentInfo> components{};

        // Reported value
        Types::Value value{};
        Types::Timestamp timestamp{};
    };

    struct DecoderWriterState
    {
        // Active callback
        std::string_view decoderId{};
        std::vector<DecoderProposal> *proposals = nullptr;
        std::size_t maximumProposals = 0;
        bool immediate = false;

        // Callback failure
        GameWIP::Status::Types::Status failure{};
    };

    struct DecoderProposalBatch
    {
        std::string_view decoderId{};
        std::span<const DecoderProposal> proposals{};
    };

    struct DecoderSourceRecord
    {
        // Backend and merged-device identity
        std::string key{};
        BackendSourceRef id{};
        Types::DeviceId device{};
        std::size_t sourceIndex = 0;

        // Latest descriptor snapshot
        SourceDescriptorView descriptor{};
        std::string backendName{};
        std::string name{};
        std::string manufacturer{};
        std::string persistentKey{};

        // Batch state
        bool seen = false;
        bool reported = false;
    };

    struct DecoderElementRecord
    {
        // Backend and decoded-control identity
        std::string key{};
        BackendElementRef id{};
        Types::ElementId element{};

        // Latest descriptor snapshot
        ElementDescriptorView descriptor{};
        std::string name{};
        std::string persistentKey{};
        std::vector<Types::ComponentInfo> components{};

        // Batch state
        bool seen = false;
        bool reported = false;
    };

    struct DecodedElementRecord
    {
        std::string key{};
        BackendSourceRef source{};
        Types::ElementId element{};
    };

    class DecoderManager final
    {
    public:
        DecoderManager() = default;
        DecoderManager(const DecoderManager &) = delete;
        DecoderManager &operator=(const DecoderManager &) = delete;

        [[nodiscard]] GameWIP::Status::Types::Result<void> add(
            std::string_view id,
            std::unique_ptr<Decoder> decoder,
            const DecoderOptions &options) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> start() noexcept;
        void stop() noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> process(SystemState &state, bool immediate = false) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> apply(SystemState &state) noexcept;
        [[nodiscard]] bool hasEnabledDecoders() const noexcept;
        [[nodiscard]] bool wantsRawReports() const noexcept;
        [[nodiscard]] bool requestsRawReports() const noexcept;
        [[nodiscard]] std::uint64_t failureCount() const noexcept;

    private:
        [[nodiscard]] GameWIP::Status::Types::Result<void> process(const DecoderBatchView &batch);
        [[nodiscard]] GameWIP::Status::Types::Result<void> updateDescriptors(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyGroups(SystemState &state);
        void refreshSourceBindings(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyElements(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyValues(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Status cleanupFailedDecoders(SystemState &state) noexcept;

        friend GameWIP::Status::Types::Status processDecoders(SystemState &state, bool immediate) noexcept;

        struct Entry
        {
            // Decoder instance and lifecycle
            std::string id{};
            std::unique_ptr<Decoder> decoder{};
            DecoderOptions options{};
            bool enabled = true;
            bool started = false;
            bool cleanupPending = false;

            // Current callback output and published controls
            std::vector<DecoderProposal> proposals{};
            std::vector<DecodedElementRecord> elements{};
        };

        // Active decoder instances and batch state
        std::vector<Entry> entries_{};
        std::vector<DecoderProposalBatch> proposalBatches_{};
        std::vector<DecoderSourceRecord> sources_{};
        std::vector<DecoderElementRecord> elements_{};
        std::vector<std::uint32_t> elementRecordsBySlot_{};
        std::vector<SourceChangeView> sourceChanges_{};
        std::vector<ElementChangeView> elementChanges_{};
        std::vector<ObservationView> observations_{};
        std::vector<RawReportView> rawReports_{};
        std::uint64_t failureCount_ = 0;
        std::uint64_t descriptorRevision_ = 0;
        bool hasDescriptorRevision_ = false;
        std::uint64_t nextSourceId_ = 1;
        std::uint32_t nextElementSlot_ = 1;
    };

    [[nodiscard]] GameWIP::Status::Types::Status processDecoders(SystemState &state, bool immediate = false) noexcept;
    void processDecodersImmediately(SystemState &state) noexcept;
} // namespace GameWIP::Input::Internal
