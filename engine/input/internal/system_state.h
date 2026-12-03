/// @file system_state.h
/// @brief Private state shared by the portable Input implementation.
#pragma once

#include "input/system.h"
#include "input/internal/decoder_state.h"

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

    /// @brief Private storage for one owner-thread-affine System instance.
    struct SystemState
    {
        /// @brief Callback used by an attached native source before a frame is copied.
        using NativeCaptureHook = void (*)(SystemState &, void *) noexcept;

        // Session ownership and configuration
        /// @brief Thread that opened the system and owns its mutable operations.
        std::thread::id ownerThread{};
        /// @brief Whether the system currently has an open capture session.
        bool open = false;
        /// @brief Configuration copied at the last successful open operation.
        Types::Configuration configuration{};
        /// @brief Session token allowing producers to detect System destruction safely.
        std::shared_ptr<void> sessionLifetime{};

        // Session identity and event sequencing
        /// @brief Runtime identity shared by all IDs from this open session.
        std::uint64_t instance = 0;
        /// @brief Next runtime device slot to allocate.
        std::uint32_t nextDeviceSlot = 1;
        /// @brief Next runtime element slot to allocate.
        std::uint32_t nextElementSlot = 1;
        /// @brief Sequence assigned to the next published frame or event.
        std::uint64_t nextSequence = 1;
        /// @brief Monotonic revision for descriptor changes.
        std::uint64_t deviceRevision = 0;
        /// @brief Whether text events are accepted for the current session.
        bool textEnabled = true;

        // Native capture hooks
        /// @brief Native source hook invoked before a capture copy.
        NativeCaptureHook nativeBeforeCapture = nullptr;
        /// @brief Native source cleanup hook invoked while closing the session.
        NativeCaptureHook nativeClose = nullptr;
        /// @brief Opaque native source context passed to native hooks.
        void *nativeContext = nullptr;

        // Published device and element state
        /// @brief Current device descriptors owned by this system.
        std::vector<Types::DeviceInfo> devices{};
        /// @brief Latest state for every element seen during this session.
        std::vector<Types::ElementState> states{};
        /// @brief Decoder suppression reference counts indexed by element slot.
        std::vector<std::uint32_t> elementSuppressionCounts{};
        /// @brief Number of currently hidden element states.
        std::size_t suppressedElementCount = 0;
        /// @brief Cached public descriptors when native elements are suppressed.
        std::vector<Types::DeviceInfo> exposedDevices{};
        /// @brief Whether exposedDevices matches the current descriptor revision.
        bool exposedDevicesValid = false;
        std::uint64_t exposedDevicesRevision = 0;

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
        /// @brief Raw reports accumulated since the previous successful capture.
        std::vector<Types::RawReport> pendingRawReports{};
        /// @brief Parsed HID fields stored by the adjacent report ranges.
        std::vector<Types::HidFieldValue> pendingHidFields{};
        /// @brief Field range corresponding to each pending raw report.
        std::vector<RawReportFieldRange> pendingRawReportFieldRanges{};
        /// @brief Last event sequence already processed by the decoder pipeline.
        std::uint64_t decoderProcessedSequence = 0;
        /// @brief First pending raw report not yet processed by decoders.
        std::size_t decoderRawReportCursor = 0;
        /// @brief Whether the caller requested raw reports in captured frames.
        bool captureRawReportsRequested = false;
        /// @brief Whether an enabled decoder needs parsed fields beside raw reports.
        bool captureParsedHidFields = false;
        /// @brief Text accumulated since the previous successful capture.
        std::string pendingTextUtf8{};
        /// @brief Number of events discarded since the previous successful capture.
        std::uint64_t pendingDroppedEvents = 0;
        /// @brief Whether this interval contains an observable discontinuity.
        bool pendingDiscontinuity = false;
        /// @brief Health counters for the current open session.
        Types::Health health{};
        /// @brief Aggregated invalid-report reasons; empty until the first invalid report.
        std::vector<Types::InvalidReportFailureInfo> invalidReportFailures{};
        /// @brief Pipeline failure waiting to be returned by capture.
        GameWIP::Status::Types::Status pendingDecoderFailure{};

        // Optional decoder pipeline
        /// @brief Registered device decoders; absent when unused.
        std::unique_ptr<DecoderManager> decoders{};

        // Event publication
        /// @brief Appends an event or records a bounded-queue drop.
        /// @param event Event to append.
        void appendEvent(Types::Event event) noexcept;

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
