/// @file decoder_state.h
/// @brief Private decoder batches and lifecycle state.
#pragma once

#include "input/decoder.h"
#include "input/system.h"
#include "hid/device.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GameWIP::Input::Internal
{
    struct SystemState;

    /// ------------------------------------------------------------
    /// Decoder proposals
    /// ------------------------------------------------------------

    struct DecoderProposal
    {
        // Proposal kind
        enum class Kind : std::uint8_t
        {
            GroupSources,
            AddElement,
            RemoveElement,
            SetDeviceMetadata,
            SetStandardId,
            SuppressElement,
            RestoreElement,
            ReportValue,
            InvalidateValue,
            MarkDiscontinuity,
            RequestFeatureReport
        };

        Kind kind = Kind::GroupSources;

        // Proposal identity
        std::string key{};
        std::string name{};
        std::string displayName{};
        std::string persistentKey{};

        // Referenced backend objects
        std::vector<BackendSourceRef> sources{};
        BackendSourceRef source{};
        BackendElementRef element{};
        bool observeValues = false;

        // Decoded control description
        Types::IdentityConfidence confidence = Types::IdentityConfidence::None;
        Types::DeviceCategory categories = Types::DeviceCategory::None;
        Types::ControlIdentity identity{};
        Types::ControlCategory controlCategories = Types::ControlCategory::None;
        Types::ControlKind controlKind = Types::ControlKind::Unknown;
        std::optional<Types::StandardId> standard{};
        Types::ValueKind valueKind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        std::vector<Types::ComponentInfo> components{};

        // Reported value
        Types::Value value{};
        Types::Timestamp timestamp{};

        // Feature-report request
        std::uint64_t requestId = 0;
        std::uint8_t reportId = 0;
    };

    struct DecoderWriterState
    {
        // Active callback
        std::string_view decoderId{};
        std::vector<DecoderProposal> *proposals = nullptr;
        bool *standardIdsDirty = nullptr;
        std::size_t maximumProposals = 0;
        bool immediate = false;

        // Feature-report access
        bool featureReportsEnabled = false;
        std::size_t maximumPendingFeatureRequests = 0;
        std::size_t *outstandingFeatureRequests = nullptr;
        std::uint64_t *nextFeatureRequestId = nullptr;

        // Callback failure
        GameWIP::Status::Types::Status failure{};
    };

    struct DecoderProposalBatch
    {
        std::string_view decoderId{};
        std::span<const DecoderProposal> proposals{};
    };

    /// ------------------------------------------------------------
    /// Descriptor records
    /// ------------------------------------------------------------

    struct OwnedSourceDescriptor
    {
        Types::DeviceOrigin origin = Types::DeviceOrigin::Physical;
        Types::BackendKind backend = Types::BackendKind::Synthetic;
        std::string backendName{};
        std::string name{};
        std::string manufacturer{};
        std::string persistentKey{};
        Types::IdentityConfidence identityConfidence = Types::IdentityConfidence::None;
        std::optional<std::uint16_t> vendorId{};
        std::optional<std::uint16_t> productId{};
        bool connected = true;
        Types::DeviceCategory categories = Types::DeviceCategory::None;
        Types::DeviceId logicalDevice{};

        [[nodiscard]] SourceDescriptorView view() const noexcept
        {
            return {
                .origin = origin,
                .backend = backend,
                .backendName = backendName,
                .logicalDevice = logicalDevice,
                .name = name,
                .manufacturer = manufacturer,
                .persistentKey = persistentKey,
                .identityConfidence = identityConfidence,
                .vendorId = vendorId,
                .productId = productId,
                .connected = connected,
                .categories = categories,
            };
        }
    };

    struct OwnedElementDescriptor
    {
        std::string name{};
        std::string persistentKey{};
        Types::ControlIdentity identity{};
        Types::ControlCategory categories = Types::ControlCategory::None;
        Types::ControlKind controlKind = Types::ControlKind::Unknown;
        Types::ValueKind kind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        std::vector<Types::ComponentInfo> components{};
        Types::ValueProvenance provenance = Types::ValueProvenance::NativeDecoded;

        [[nodiscard]] ElementDescriptorView view() const noexcept
        {
            return {
                .name = name,
                .persistentKey = persistentKey,
                .identity = identity,
                .categories = categories,
                .controlKind = controlKind,
                .kind = kind,
                .reporting = reporting,
                .components = std::span<const Types::ComponentInfo>{components},
                .provenance = provenance,
            };
        }
    };

    struct DecoderSourceRecord
    {
        // Backend and merged-device identity
        std::string key{};
        BackendSourceRef id{};
        Types::DeviceId device{};
        std::size_t sourceIndex = 0;

        // Own descriptor strings; callback views are created only when needed.
        OwnedSourceDescriptor descriptor{};
        std::string transportLocator{};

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

        // Own descriptor strings and components; callback views are created only when needed.
        OwnedElementDescriptor descriptor{};

        // Batch state
        bool seen = false;
        bool reported = false;
    };

    struct DecodedElementRecord
    {
        // Published control identity
        std::string key{};
        BackendSourceRef source{};
        Types::ElementId element{};
    };

    struct NativeElementSuppressionRecord
    {
        BackendElementRef element{};
        Types::ElementId inputElement{};
        bool observeValues = false;
    };

    /// ------------------------------------------------------------
    /// Decoder lifecycle
    /// ------------------------------------------------------------

    class DecoderManager final
    {
    public:
        DecoderManager() = default;
        DecoderManager(const DecoderManager &) = delete;
        DecoderManager &operator=(const DecoderManager &) = delete;

        // Registration and lifecycle
        [[nodiscard]] GameWIP::Status::Types::Result<void> add(
            std::string_view id,
            std::unique_ptr<Decoder> decoder,
            const DecoderOptions &options) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> start() noexcept;
        void stop() noexcept;

        // Batch processing
        [[nodiscard]] GameWIP::Status::Types::Result<void> process(SystemState &state, bool immediate = false) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> apply(SystemState &state) noexcept;

        // Runtime state
        [[nodiscard]] bool hasEnabledDecoders() const noexcept;
        [[nodiscard]] bool wantsSourceObservations() const noexcept;
        [[nodiscard]] bool wantsRawReports() const noexcept;
        [[nodiscard]] bool requestsRawReports() const noexcept;
        [[nodiscard]] bool wantsParsedHidFields() const noexcept;
        [[nodiscard]] bool requestsParsedHidFields() const noexcept;
        [[nodiscard]] bool observesSuppressedElement(const SystemState &state, Types::ElementId element) const noexcept;
        [[nodiscard]] std::uint64_t failureCount() const noexcept;
        [[nodiscard]] std::span<const Types::DecoderFailureInfo> failures() const noexcept;
        [[nodiscard]] std::string_view decoderName(Types::DecoderId id) const noexcept;

    private:
        // Batch collection and validation
        [[nodiscard]] GameWIP::Status::Types::Result<void> process(const DecoderBatchView &batch);
        [[nodiscard]] GameWIP::Status::Types::Result<void> updateDescriptors(SystemState &state);

        // Proposal application
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyGroups(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyDeviceMetadata(SystemState &state);
        void refreshSourceBindings(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyElements(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyStandardIds(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applySuppressions(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyValues(SystemState &state);

        // Feature reports
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyFeatureRequests(SystemState &state);
        [[nodiscard]] GameWIP::Status::Types::Result<void> pollFeatureReports() noexcept;
        void retireFeatureTransports() noexcept;

        // Failure cleanup
        [[nodiscard]] GameWIP::Status::Types::Status cleanupFailedDecoders(SystemState &state) noexcept;

        friend GameWIP::Status::Types::Status processDecoders(SystemState &state, bool immediate) noexcept;

        struct Entry
        {
            // Feature-report transport records
            struct FeatureTransport
            {
                // Open transport
                BackendSourceRef source{};
                std::string transportLocator{};
                GameWIP::HID::DeviceConnection connection{};

                // Reusable report storage
                std::vector<std::byte> scratch{};
            };

            struct PendingFeatureRequest
            {
                // Request identity
                BackendSourceRef source{};
                std::uint64_t requestId = 0;
                std::uint64_t transportRequestId = 0;

                // Completion storage
                std::vector<std::byte> bytes{};
            };

            struct CompletedFeatureReport
            {
                // Request result
                BackendSourceRef source{};
                std::uint64_t requestId = 0;
                GameWIP::Status::Types::Status status{};
                std::vector<std::byte> bytes{};
            };

            struct DeviceMetadataRecord
            {
                BackendSourceRef source{};
                std::string displayName{};
                Types::DeviceCategory categories = Types::DeviceCategory::None;
            };

            struct StandardIdRecord
            {
                BackendElementRef element{};
                Types::StandardId standard{};
            };

            // Decoder instance and lifecycle
            Types::DecoderId token{};
            std::string id{};
            std::unique_ptr<Decoder> decoder{};
            DecoderOptions options{};
            bool enabled = true;
            bool started = false;
            bool cleanupPending = false;

            // Decoder proposals and published controls
            std::vector<DecoderProposal> proposals{};
            std::vector<DecodedElementRecord> elements{};
            std::vector<NativeElementSuppressionRecord> nativeSuppressions{};
            std::vector<DeviceMetadataRecord> deviceMetadata{};
            std::vector<StandardIdRecord> standardIds{};

            // Feature-report request state
            std::vector<FeatureTransport> featureTransports{};
            std::vector<PendingFeatureRequest> pendingFeatureRequests{};
            std::vector<CompletedFeatureReport> completedFeatureReports{};
            std::vector<FeatureReportView> featureViews{};
            std::size_t outstandingFeatureRequests = 0;
            std::uint64_t nextFeatureRequestId = 1;
        };

        // Failure reporting
        void recordFailure(const Entry &entry, Types::DecoderFailureStage stage, GameWIP::Status::Types::Status status) noexcept;
        void disableFailedDecoder(Entry &entry, Types::DecoderFailureStage stage, GameWIP::Status::Types::Status status) noexcept;

        // Active decoder instances and batch state
        std::vector<Entry> entries_{};
        std::vector<DecoderProposalBatch> proposalBatches_{};
        std::vector<DecoderSourceRecord> sources_{};
        std::vector<DecoderElementRecord> elements_{};
        std::vector<std::uint32_t> elementRecordsBySlot_{};
        std::vector<SourceChangeView> sourceChanges_{};
        std::vector<ElementChangeView> elementChanges_{};
        std::vector<ObservationView> observations_{};
        std::vector<ObservationView> suppressedObservations_{};
        std::vector<ObservationView> entrySuppressedObservations_{};
        std::vector<ObservationView> entryObservations_{};
        std::vector<RawReportView> rawReports_{};
        std::vector<RawReportView> rawReportsWithoutFields_{};
        std::vector<Types::DecoderFailureInfo> failures_{};
        std::uint64_t failureCount_ = 0;
        std::uint64_t descriptorRevision_ = 0;
        bool hasDescriptorRevision_ = false;
        std::uint64_t nextSourceId_ = 1;
        std::uint32_t nextElementSlot_ = 1;
        bool deviceMetadataDirty_ = false;
        bool standardIdsDirty_ = false;
    };

    [[nodiscard]] GameWIP::Status::Types::Status processDecoders(SystemState &state, bool immediate = false) noexcept;
    void processDecodersImmediately(SystemState &state) noexcept;
} // namespace GameWIP::Input::Internal
