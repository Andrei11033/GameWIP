/// @file system_state.h
/// @brief Private state shared by the portable Input implementation.
#pragma once

#include "input/system.h"
#include "input/internal/decoder_state.h"
#include "input/internal/provider_registry.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace GameWIP::Input::Internal
{
    struct RawReportFieldRange
    {
        std::size_t offset = 0;
        std::size_t count = 0;
    };

    struct PendingControlObservation
    {
        std::uint64_t sequence = 0;
        Types::Timestamp timestamp{};
        Types::SurfaceId surface{};
        Types::ElementId element{};
        Types::DeviceId device{};
        Types::ControlIdentity identity{};
        Types::EventCause cause = Types::EventCause::Reported;
        bool previousKnown = false;
        bool previousActive = false;
        bool currentKnown = false;
        bool currentActive = false;
    };

    struct LogicalControlGroup
    {
        Types::DeviceId device{};
        Types::ControlIdentity identity{};
        Types::SurfaceId surface{};
        std::size_t activeSources = 0;
        std::size_t knownSources = 0;
        bool currentlyPresent = false;
    };

    struct LogicalValueCandidate
    {
        std::size_t groupIndex = 0;
        Types::ElementId element{};
        Types::DeviceId device{};
        Types::ControlIdentity identity{};
        Types::ValueKind kind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        std::int32_t priority = 0;
        std::uint64_t backendOrder = 0;
    };

    struct LogicalValueGroup
    {
        Types::DeviceId device{};
        Types::ControlIdentity identity{};
        Types::SurfaceId surface{};
        Types::ValueKind kind = Types::ValueKind::None;
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;
        Types::ElementId selectedElement{};
        Types::ElementId currentSelectedElement{};
        Types::Value value{};
        bool valueKnown = false;
        Types::Value currentValue{};
        Types::ValueValidity currentValidity = Types::ValueValidity::Unknown;
        Types::ValueKind currentKind = Types::ValueKind::None;
        Types::ReportingMode currentReporting = Types::ReportingMode::Absolute;
        std::uint64_t latestEventSequence = 0;
        Types::Timestamp latestEventTimestamp{};
        Types::EventCause latestEventCause = Types::EventCause::Reported;
        bool observedThisInterval = false;
        bool invalidatedThisInterval = false;
    };

    /// @brief Private storage for one owner-thread-affine System instance.
    // NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding): One state per System; keep lifecycle groups together.
    struct SystemState
    {
        // Session ownership and configuration
        /// @brief Thread that opened the system and owns its mutable operations.
        std::thread::id ownerThread{};
        /// @brief Configuration copied at the last successful open operation.
        Types::Configuration configuration{};
        /// @brief Session token allowing producers to detect System destruction safely.
        std::shared_ptr<void> sessionLifetime{};
        /// @brief Whether the system currently has an open capture session.
        bool open = false;
        /// @brief Whether provider cleanup is pending after a failed close attempt.
        bool closing = false;

        // Session identity and event sequencing
        /// @brief Runtime identity shared by all IDs from this open session.
        std::uint64_t instance = 0;
        /// @brief Sequence assigned to the next published frame or event.
        std::uint64_t nextSequence = 1;
        /// @brief Monotonic revision for descriptor changes.
        std::uint64_t deviceRevision = 0;
        /// @brief Next runtime device slot to allocate.
        std::uint32_t nextDeviceSlot = 1;
        /// @brief Next runtime element slot to allocate.
        std::uint32_t nextElementSlot = 1;
        /// @brief Whether text events are accepted for the current session.
        bool textEnabled = true;
        /// @brief Whether an enabled decoder needs every source element observation.
        bool captureDecoderSourceObservations = false;

        // System-owned providers
        /// @brief Next provider registration token for this System lifetime.
        std::uint64_t nextProviderToken = 1;
        /// @brief Providers polled by this System before each frame is published.
        std::vector<ProviderRegistration> providers{};
        /// @brief Field-specific backend priorities and stable registration order.
        std::vector<BackendPriorityRegistration> backendPriorities{};
        std::uint64_t nextBackendRegistrationOrder = 1;
        /// @brief Availability status for supported platform backends.
        std::vector<Types::BackendInfo> backendStatuses{};
        /// @brief Whether provider callbacks are currently being dispatched.
        bool providerDispatchActive = false;
        /// @brief Surface associated with the Desktop message currently being forwarded.
        Types::SurfaceId activeSurface{};
        /// @brief Native window associated with the Desktop message currently being forwarded.
        void *activeWindowHandle = nullptr;

        // Published device and element state
        /// @brief Current device descriptors owned by this system.
        std::vector<Types::DeviceInfo> devices{};
        /// @brief Latest state for every element seen during this session.
        std::vector<Types::ElementState> states{};
        /// @brief Decoder suppression reference counts indexed by element slot.
        std::vector<std::uint32_t> elementSuppressionCounts{};
        /// @brief Cached public descriptors when native elements are suppressed.
        std::vector<Types::DeviceInfo> exposedDevices{};
        /// @brief Descriptor revision used to build the exposed-device cache.
        std::uint64_t exposedDevicesRevision = 0;
        /// @brief Number of currently hidden element states.
        std::size_t suppressedElementCount = 0;
        /// @brief Whether exposedDevices matches the current descriptor revision.
        bool exposedDevicesValid = false;

        // Decoder-owned native control visibility
        /// @brief Returns whether a control is hidden from public Input views.
        [[nodiscard]] bool isElementSuppressed(Types::ElementId id) const noexcept;

        /// @brief Adds one decoder's suppression reference for a native control.
        [[nodiscard]] GameWIP::Status::Types::Status suppressElement(Types::ElementId id) noexcept;

        /// @brief Removes one decoder's suppression reference for a native control.
        [[nodiscard]] GameWIP::Status::Types::Status restoreElement(Types::ElementId id) noexcept;

        /// @brief Transfers suppression references when two elements are merged.
        void mergeElementSuppressions(Types::ElementId source, Types::ElementId destination) noexcept;

        /// @brief Clears suppression references when a backend removes a control.
        void clearElementSuppressions(Types::ElementId id) noexcept;

        /// @brief Returns current public descriptors, filtering suppressed controls.
        [[nodiscard]] const std::vector<Types::DeviceInfo> &publicDevices();

        /// @brief Appends element state and its matching suppression count.
        void appendElementState(Types::ElementState state);

        // Retired identities retained for native backend bindings after grouping.
        std::vector<std::pair<Types::DeviceId, Types::DeviceId>> deviceAliases{};
        std::vector<std::pair<Types::ElementId, Types::ElementId>> elementAliases{};

        // Source ownership retained when a control key is not source-scoped.
        struct ElementSourceBinding
        {
            Types::ElementId element{};
            Types::DeviceId device{};
            std::size_t sourceIndex = 0;
        };
        std::vector<ElementSourceBinding> elementSourceBindings{};

        // Logical device identity aliases
        struct DeviceIdentityAlias
        {
            std::string key{};
            Types::DeviceId device{};
        };
        std::vector<DeviceIdentityAlias> deviceIdentityAliases{};

        // Pending frame data
        /// @brief Events accumulated since the previous successful capture.
        std::vector<Types::Event> pendingEvents{};
        /// @brief Latest per-element numeric events when exact source details are not requested.
        std::vector<Types::Event> pendingCoalescedValueEvents{};
        /// @brief Direct element-slot lookup into pendingCoalescedValueEvents.
        std::vector<std::size_t> coalescedValueEventByElementSlot{};
        /// @brief Hidden native observations retained only for decoders that own their suppression.
        std::vector<Types::Event> pendingDecoderEvents{};
        /// @brief Identified Boolean source transitions used to build logical control events.
        std::vector<PendingControlObservation> pendingControlObservations{};
        /// @brief Logical control transitions prepared for the next frame.
        std::vector<Types::Event> pendingControlEvents{};
        /// @brief Identified numeric transitions prepared from the selected backend source.
        std::vector<Types::Event> pendingValueEvents{};
        /// @brief Reusable aggregation groups for controls observed in the pending interval.
        std::vector<LogicalControlGroup> logicalControlGroups{};
        /// @brief Canonical numeric control groups retained across captures.
        std::vector<LogicalValueGroup> logicalValueGroups{};
        /// @brief Backend elements sorted by logical control and declared priority.
        std::vector<LogicalValueCandidate> logicalValueCandidates{};
        /// @brief Direct element-slot to logical numeric group lookup for frame-event coalescing.
        std::vector<std::size_t> logicalValueGroupByElementSlot{};
        /// @brief Descriptor revision represented by the cached logical-control groups.
        std::uint64_t logicalControlGroupsRevision = 0;
        /// @brief Whether descriptor or event loss requires rebuilding aggregate state.
        bool logicalControlGroupsDirty = true;
        /// @brief Descriptor revision represented by the cached numeric control groups.
        std::uint64_t logicalValueGroupsRevision = 0;
        /// @brief Whether cached numeric control membership needs rebuilding.
        bool logicalValueGroupsDirty = true;
        /// @brief Whether a dropped aggregate-control event makes interval edges unreliable.
        bool pendingControlAggregationIncomplete = false;
        /// @brief Raw reports accumulated since the previous successful capture.
        std::vector<Types::RawReport> pendingRawReports{};
        /// @brief Parsed HID fields stored by the adjacent report ranges.
        std::vector<Types::HidFieldValue> pendingHidFields{};
        /// @brief Field range corresponding to each pending raw report.
        std::vector<RawReportFieldRange> pendingRawReportFieldRanges{};
        /// @brief Text accumulated since the previous successful capture.
        std::string pendingTextUtf8{};
        /// @brief Last event sequence already processed by the decoder pipeline.
        std::uint64_t decoderProcessedSequence = 0;
        /// @brief First pending raw report not yet processed by decoders.
        std::size_t decoderRawReportCursor = 0;
        /// @brief Number of events discarded since the previous successful capture.
        std::uint64_t pendingDroppedEvents = 0;
        /// @brief Number of reported backend observations discarded since the previous successful capture.
        std::uint64_t pendingDroppedObservations = 0;
        /// @brief Health counters for the current open session.
        Types::Health health{};
        /// @brief Maximum distinct invalid-report reasons retained in one session.
        static constexpr std::size_t kMaximumInvalidReportDetails = 256;
        /// @brief Aggregated invalid-report reasons; empty until the first invalid report.
        std::vector<Types::InvalidReportFailureInfo> invalidReportFailures{};
        /// @brief Maximum distinct backend failure reasons retained in one session.
        static constexpr std::size_t kMaximumBackendFailureDetails = 256;
        /// @brief Aggregated backend failure reasons; empty until the first backend failure.
        std::vector<Types::BackendFailureInfo> backendFailureDetails{};
        /// @brief Pipeline failure waiting to be returned by capture.
        GameWIP::Status::Types::Status pendingDecoderFailure{};
        /// @brief Whether the caller requested raw reports in captured frames.
        bool captureRawReportsRequested = false;
        /// @brief Whether an enabled decoder needs parsed fields beside raw reports.
        bool captureParsedHidFields = false;
        /// @brief Whether this interval contains an observable discontinuity.
        bool pendingDiscontinuity = false;

        // Optional decoder pipeline
        /// @brief Registered device decoders; absent when unused.
        std::unique_ptr<DecoderManager> decoders{};

        // Event publication
        /// @brief Appends an event or records a bounded-queue drop.
        /// @param event Event to append.
        void appendEvent(Types::Event event) noexcept;

        /// @brief Coalesces numeric source changes to one frame summary per element.
        /// @param event Numeric element event to retain.
        void appendCoalescedValueEvent(Types::Event event) noexcept;

        /// @brief Rebuilds the slot lookup after queued value events are removed or retargeted.
        void rebuildCoalescedValueEventIndex() noexcept;

        /// @brief Retains a suppressed native observation for its decoder owners only.
        /// @param event Suppressed native control observation.
        void appendDecoderEvent(Types::Event event) noexcept;

        /// @brief Reduces compatible source observations to logical control transitions.
        [[nodiscard]] GameWIP::Status::Types::Status prepareLogicalControlEvents() noexcept;

        /// @brief Rebuilds cached logical controls after descriptor changes or lost observations.
        [[nodiscard]] GameWIP::Status::Types::Status rebuildLogicalControlGroups() noexcept;

        /// @brief Rebuilds the canonical numeric controls and ordered source candidates.
        [[nodiscard]] GameWIP::Status::Types::Status rebuildLogicalValueGroups() noexcept;

        /// @brief Selects each group's source and prepares one logical numeric event per control interval.
        [[nodiscard]] GameWIP::Status::Types::Status prepareLogicalValueEvents() noexcept;

        /// @brief Commits selected numeric state after its frame has been published successfully.
        void commitLogicalValueState() noexcept;

        /// @brief Counts an invalid report and retains its reason when storage permits.
        /// @param code Portable rejection category.
        /// @param context Static explanation of the rejected report.
        /// @param backend Backend responsible, when known.
        /// @param device Device associated with the report, when known.
        /// @param nativeCode Optional backend error retained for diagnostics.
        void recordInvalidReport(
            GameWIP::Status::Types::Code code,
            std::string_view context,
            std::optional<Types::BackendKind> backend = std::nullopt,
            std::optional<Types::DeviceId> device = std::nullopt,
            std::optional<GameWIP::Status::Types::NativeCode> nativeCode = std::nullopt) noexcept;

        /// @brief Retains one rejected observation's status and optional diagnostic detail.
        void recordInvalidReport(
            const GameWIP::Status::Types::Status &status,
            std::string_view context,
            std::optional<Types::BackendKind> backend = std::nullopt,
            std::optional<Types::DeviceId> device = std::nullopt) noexcept;

        /// @brief Counts a backend failure and retains its reason when storage permits.
        /// @param backend Backend responsible, when known.
        /// @param device Device associated with the failure, when known.
        /// @param context Static explanation of the failed operation.
        /// @param status Portable failure status and optional native diagnostic.
        void recordBackendFailure(
            std::optional<Types::BackendKind> backend,
            std::optional<Types::DeviceId> device,
            std::string_view context,
            const GameWIP::Status::Types::Status &status,
            bool recoveredByFallback = false) noexcept;

        // Device and element lookup
        /// @brief Finds a device descriptor by runtime ID.
        /// @param id Runtime device ID to find.
        /// @return Device descriptor index, or `devices.size()` when absent.
        [[nodiscard]] std::size_t findDeviceIndex(Types::DeviceId id) const noexcept;

        /// @brief Resolves a retired device identity to its current logical device.
        [[nodiscard]] Types::DeviceId resolveDeviceId(Types::DeviceId id) const noexcept;

        /// @brief Resolves a retired element identity to its current logical element.
        [[nodiscard]] Types::ElementId resolveElementId(Types::ElementId id) const noexcept;

        /// @brief Finds an element descriptor by runtime ID.
        /// @param id Runtime element ID to find.
        /// @return Pair of device and element indices, or invalid indices when absent.
        [[nodiscard]] std::pair<std::size_t, std::size_t> findElementIndex(Types::ElementId id) const noexcept;

        /// @brief Finds the latest state by runtime element ID.
        /// @param id Runtime element ID to find.
        /// @return State index, or `states.size()` when absent.
        /// @details Element slots are allocated monotonically and states are
        /// retained in that same slot order for the open session, allowing
        /// direct lookup without a per-element hash table.
        [[nodiscard]] std::size_t findStateIndex(Types::ElementId id) const noexcept;

        /// @brief Finds a device descriptor and element descriptor by runtime ID.
        /// @param id Runtime element ID to find.
        /// @return Mutable element descriptor, or null when absent.
        [[nodiscard]] Types::ElementInfo *findElement(Types::ElementId id) noexcept;

        /// @brief Finds a device descriptor and element descriptor by runtime ID.
        /// @param id Runtime element ID to find.
        /// @return Immutable element descriptor, or null when absent.
        [[nodiscard]] const Types::ElementInfo *findElement(Types::ElementId id) const noexcept;
    };
} // namespace GameWIP::Input::Internal
