/// @file decoder.h
/// @brief Optional device decoder API for GameWIP Input.
#pragma once

#include "input/types.h"
#include "status/result.h"

#if defined(__has_include)
#if __has_include("input/input_export.h")
#include "input/input_export.h"
#endif
#endif
#ifndef INPUT_EXPORT
#define INPUT_EXPORT
#endif

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace GameWIP::Input
{
    /// ------------------------------------------------------------
    /// Backend references
    /// ------------------------------------------------------------

    /// @brief Session-scoped reference to one backend source.
    struct BackendSourceRef
    {
        std::uint64_t value = 0; ///< Opaque reference assigned for the active System session.

        /// @brief Reports whether this reference identifies a source.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return value != 0;
        }

        friend constexpr bool operator==(BackendSourceRef, BackendSourceRef) noexcept = default;
    };

    /// @brief Session-scoped reference to one backend control.
    struct BackendElementRef
    {
        BackendSourceRef source{}; ///< Source that published the control.
        std::uint32_t slot = 0;    ///< Opaque control reference within that source.

        /// @brief Reports whether this reference identifies a source control.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return source.isValid() && slot != 0;
        }

        friend constexpr bool operator==(BackendElementRef, BackendElementRef) noexcept = default;
    };

    /// ------------------------------------------------------------
    /// Descriptor views
    /// ------------------------------------------------------------

    /// @brief Change reported for a backend descriptor.
    enum class DescriptorChange : std::uint8_t
    {
        Added,
        Updated,
        Removed
    };

    /// @brief Borrowed backend source metadata.
    struct SourceDescriptorView
    {
        // Backend identity
        Types::DeviceOrigin origin = Types::DeviceOrigin::Physical; ///< Origin reported by the backend.
        Types::BackendKind backend = Types::BackendKind::Synthetic; ///< Backend that owns the source.
        std::string_view backendName{};                             ///< Backend-specific source label.
        Types::DeviceId logicalDevice{};                            ///< Current logical device containing this source.

        // Device identity
        std::string_view name{};                                                        ///< Human-readable device name.
        std::string_view manufacturer{};                                                ///< Human-readable manufacturer.
        std::string_view persistentKey{};                                               ///< Stable backend identity when available.
        Types::IdentityConfidence identityConfidence = Types::IdentityConfidence::None; ///< Backend identity confidence.
        std::optional<std::uint16_t> vendorId{};                                        ///< Vendor identifier when available.
        std::optional<std::uint16_t> productId{};                                       ///< Product identifier when available.

        // Connection state and known capabilities
        bool connected = true;                                          ///< Whether the source is connected.
        Types::DeviceCategory categories = Types::DeviceCategory::None; ///< Capabilities identified by the backend.
    };

    /// @brief Optional presentation and capability metadata supplied by a decoder.
    /// @details Each call replaces this decoder's metadata for the source. Empty values clear that part of its contribution.
    struct DeviceMetadataView
    {
        // Presentation
        std::string_view displayName{}; ///< Optional label; empty means no decoder override.

        // Capabilities
        Types::DeviceCategory categories = Types::DeviceCategory::None; ///< Capabilities identified by this decoder.
    };

    /// @brief Borrowed backend control metadata.
    struct ElementDescriptorView
    {
        // Control identity
        std::string_view name{};           ///< Human-readable control name.
        std::string_view persistentKey{};  ///< Optional identity shared by this control across sources of one logical device.
        Types::ControlIdentity identity{}; ///< Semantic or generic StandardId, and/or canonical HID identity.
        Types::ControlCategory categories = Types::ControlCategory::None; ///< Descriptive control categories.
        Types::ControlKind controlKind = Types::ControlKind::Unknown;     ///< Generic control class when known.

        // Value description
        Types::ValueKind kind = Types::ValueKind::None;                  ///< Reported value type.
        Types::ReportingMode reporting = Types::ReportingMode::Absolute; ///< Absolute state or relative numeric delta/Boolean sample.
        std::span<const Types::ComponentInfo> components{};              ///< Component metadata in index order.

        // Value provenance
        Types::ValueProvenance provenance = Types::ValueProvenance::NativeDecoded; ///< How the value was produced.
    };

    /// @brief Metadata for one element authored by a decoder.
    struct DecodedElementDescriptor
    {
        // Control identity
        std::string_view name{};           ///< Human-readable control name.
        std::string_view persistentKey{};  ///< Optional identity shared by this control across sources of one logical device.
        Types::ControlIdentity identity{}; ///< Semantic or generic StandardId, and/or canonical HID identity.
        Types::ControlCategory categories = Types::ControlCategory::None; ///< Descriptive control categories.
        Types::ControlKind controlKind = Types::ControlKind::Unknown;     ///< Generic control class when known.

        // Value description
        Types::ValueKind kind = Types::ValueKind::None;                  ///< Reported value type.
        Types::ReportingMode reporting = Types::ReportingMode::Absolute; ///< Absolute state or relative numeric delta/Boolean sample.
        std::span<const Types::ComponentInfo> components{};              ///< Component metadata in index order.
    };

    /// @brief One backend source descriptor change.
    struct SourceChangeView
    {
        // Change identity
        DescriptorChange change = DescriptorChange::Added; ///< Descriptor change kind.
        BackendSourceRef source{};                         ///< Stable session source reference.

        // Descriptor snapshot
        SourceDescriptorView descriptor{}; ///< Current or removed descriptor.
    };

    /// @brief One backend control descriptor change.
    struct ElementChangeView
    {
        // Change identity
        DescriptorChange change = DescriptorChange::Added; ///< Descriptor change kind.
        BackendElementRef element{};                       ///< Stable session control reference.

        // Descriptor snapshot
        ElementDescriptorView descriptor{}; ///< Current or removed descriptor.
    };

    /// ------------------------------------------------------------
    /// Backend observations
    /// ------------------------------------------------------------

    /// @brief Kind of backend value observation.
    enum class ObservationKind : std::uint8_t
    {
        Value,
        Repeat,
        Invalidated
    };

    /// @brief One read-only backend value observation.
    struct ObservationView
    {
        // Observation identity
        std::uint64_t sequence = 0;                    ///< Input event sequence.
        BackendElementRef element{};                   ///< Observed backend control.
        ObservationKind kind = ObservationKind::Value; ///< Value, repeat, or invalidation.

        // Reported values
        Types::Value value{};         ///< Current or reported value.
        Types::Value previousValue{}; ///< Prior value when previousKnown is true.

        // Observation context
        Types::Timestamp timestamp{};                          ///< Backend observation time.
        Types::EventCause cause = Types::EventCause::Reported; ///< Reason for the observation.
        bool previousKnown = false;                            ///< Whether previousValue is a known baseline.
    };

    /// ------------------------------------------------------------
    /// Backend reports
    /// ------------------------------------------------------------

    /// @brief One opt-in raw backend report.
    struct RawReportView
    {
        // Report source
        BackendSourceRef source{};                                  ///< Source that produced the report.
        Types::BackendKind backend = Types::BackendKind::Synthetic; ///< Backend that produced the report.

        // Report data
        Types::Timestamp timestamp{};                   ///< Report receipt time.
        std::span<const std::byte> bytes{};             ///< Borrowed backend-defined bytes.
        std::span<const Types::HidFieldValue> fields{}; ///< Parsed HID fields when available.
    };

    /// @brief One completed asynchronous Feature-report request.
    struct FeatureReportView
    {
        // Request identity
        BackendSourceRef source{};   ///< Source that received the request.
        std::uint64_t requestId = 0; ///< Decoder-local request token.

        // Completion data
        GameWIP::Status::Types::Status status{}; ///< Feature operation status.
        std::span<const std::byte> bytes{};      ///< Report bytes when status is successful.
    };

    /// ------------------------------------------------------------
    /// Callback batch
    /// ------------------------------------------------------------

    /// @brief Borrowed descriptor, observation, and report batch for one callback.
    struct DecoderBatchView
    {
        // Descriptor changes
        std::span<const SourceChangeView> sources{};   ///< Changed backend sources.
        std::span<const ElementChangeView> elements{}; ///< Changed backend controls.

        // Observations and reports
        std::span<const ObservationView> observations{};     ///< Source changes delivered to decoders that request them.
        std::span<const RawReportView> rawReports{};         ///< Opted-in backend reports.
        std::span<const FeatureReportView> featureReports{}; ///< Completed opted-in Feature requests.

        // Batch state
        bool immediate = false;     ///< Descriptor batch delivered during attach or hotplug.
        bool discontinuity = false; ///< Whether the interval may be incomplete.
    };

    namespace Internal
    {
        class DecoderManager;
        struct DecoderWriterState;
    } // namespace Internal

    /// ------------------------------------------------------------
    /// Decoder output
    /// ------------------------------------------------------------

    /// @brief Collects device grouping and decoded control proposals.
    class INPUT_EXPORT DecoderWriter final
    {
    public:
        // Device grouping
        /// @brief Groups sources identified as the same physical device.
        /// @param localDeviceKey Stable decoder-local identity for the physical device.
        /// @param sources Backend sources that belong to that device.
        /// @param confidence Identity confidence assigned by the decoder.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> groupSources(
            std::string_view localDeviceKey,
            std::span<const BackendSourceRef> sources,
            Types::IdentityConfidence confidence) noexcept;

        /// @brief Sets this decoder's optional label and capabilities for one source.
        /// @details Categories are unioned across sources and decoders. The first non-empty display name in source and decoder registration order is
        /// used. Empty metadata clears this decoder's contribution for the source.
        /// @param source Source whose logical device receives the metadata.
        /// @param metadata Decoder-provided presentation and capability information.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setDeviceMetadata(BackendSourceRef source, const DeviceMetadataView &metadata) noexcept;

        // Decoded control lifecycle
        /// @brief Adds a decoded control to an existing backend source.
        /// @param source Source that owns the decoded control.
        /// @param localKey Stable decoder-local control key.
        /// @param descriptor Control metadata and reporting mode.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> addElement(
            BackendSourceRef source,
            std::string_view localKey,
            const DecodedElementDescriptor &descriptor) noexcept;

        /// @brief Removes a control previously added by this decoder.
        /// @param source Source that owns the control.
        /// @param localKey Key passed to addElement.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> removeElement(BackendSourceRef source, std::string_view localKey) noexcept;

        // Native control visibility
        /// @brief Hides a backend control from public descriptors, frame state, and events.
        /// @details Set @p observeValues to receive future values, repeats, and invalidations privately while the element is suppressed. These
        ///          observations are delivered only to this decoder and remain absent from public frames. By default, suppressed values are
        ///          discarded.
        /// @param element Backend control to suppress while this decoder owns the suppression.
        /// @param observeValues Whether this decoder needs future observations for the hidden element.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> suppressElement(BackendElementRef element, bool observeValues = false) noexcept;

        /// @brief Restores a backend control previously suppressed by this decoder.
        /// @param element Backend control passed to suppressElement.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> restoreElement(BackendElementRef element) noexcept;

        /// @brief Sets or clears the StandardId on an existing backend control.
        /// @details This updates descriptor identity only; values and control transitions are unchanged. HID identity is preserved. A decoder
        ///          cannot replace another identity contribution. Passing no value clears its assignment.
        /// @param element Backend control to annotate.
        /// @param standard Standard identity to assign, or no value to clear it.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setStandardId(
            BackendElementRef element,
            std::optional<Types::StandardId> standard) noexcept;

        // Value reporting
        /// @brief Reports a value for a control previously added by this decoder.
        /// @param source Source that owns the control.
        /// @param localElementKey Key passed to addElement.
        /// @param value Typed value to publish.
        /// @param timestamp Optional source timestamp.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> report(
            BackendSourceRef source,
            std::string_view localElementKey,
            const Types::Value &value,
            Types::Timestamp timestamp = {}) noexcept;

        /// @brief Marks a decoded control's current value unavailable.
        /// @param source Source that owns the decoded control.
        /// @param localElementKey Key passed to addElement.
        /// @param timestamp Optional source timestamp.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> invalidate(
            BackendSourceRef source,
            std::string_view localElementKey,
            Types::Timestamp timestamp = {}) noexcept;

        /// @brief Marks the current capture interval as potentially incomplete.
        /// @details Available during capture callbacks, not immediate descriptor callbacks.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> markDiscontinuity() noexcept;

        // Feature reports
        /// @brief Queues a bounded asynchronous Feature-report read.
        /// @param source Source whose transport handles the request.
        /// @param reportId Report identifier from the source descriptor, or zero when IDs are unused.
        /// @return Decoder-local token included with the later completion.
        [[nodiscard]] GameWIP::Status::Types::Result<std::uint64_t> requestFeatureReport(BackendSourceRef source, std::uint8_t reportId) noexcept;

        // DecoderWriter is a short-lived, callback-scoped view.
        DecoderWriter(const DecoderWriter &) = delete;
        DecoderWriter &operator=(const DecoderWriter &) = delete;
        DecoderWriter(DecoderWriter &&) = delete;
        DecoderWriter &operator=(DecoderWriter &&) = delete;

    private:
        friend class Internal::DecoderManager;
        explicit DecoderWriter(Internal::DecoderWriterState &state) noexcept;
        Internal::DecoderWriterState *state_ = nullptr;
    };

    /// ------------------------------------------------------------
    /// Decoder registration and lifecycle
    /// ------------------------------------------------------------

    /// @brief Per-decoder resource and proposal limits.
    struct DecoderOptions
    {
        // Requested data access
        bool sourceObservations = true; ///< Whether this decoder receives every source element observation.
        bool rawReports = false;        ///< Whether raw backend report bytes are delivered.
        bool parsedHidFields = false;   ///< Whether parsed HID fields accompany raw reports; requires rawReports.
        bool featureReports = false;    ///< Whether this decoder may request Feature reports.

        // Resource limits
        std::size_t maximumProposals = 256;            ///< Maximum proposals accepted from one callback.
        std::size_t maximumPendingFeatureRequests = 8; ///< Maximum outstanding Feature requests.
        std::size_t maximumFeatureReportBytes = 4096;  ///< Maximum bytes retained for one Feature report.
    };

    /// @brief Optional device-specific decoder invoked by an Input system.
    class INPUT_EXPORT Decoder
    {
    public:
        virtual ~Decoder() = default;

        // Session startup
        /// @brief Starts the decoder for a new Input session.
        /// @return Startup status. A failure disables this decoder for the session.
        [[nodiscard]] virtual GameWIP::Status::Types::Result<void> start() noexcept;

        // Batch processing
        /// @brief Inspects backend data and proposes device-specific decoded controls.
        /// @param input Borrowed descriptors, observations, raw reports, and Feature completions.
        /// @param output Writer that collects changes for Input to apply after callbacks finish.
        /// @return Operation status. A failure disables this decoder for the session.
        [[nodiscard]] virtual GameWIP::Status::Types::Result<void> processBatch(const DecoderBatchView &input, DecoderWriter &output) noexcept = 0;

        // Session shutdown
        /// @brief Stops the decoder after session close or a decoder failure.
        virtual void stop() noexcept;
    };

} // namespace GameWIP::Input
