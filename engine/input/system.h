/// @file system.h
/// @brief Stateful portable input system. Hardware backends are implementation details.
#pragma once

#include "input/frame.h"
#include "status/result.h"

// The Input target generates this header. Keep the fallback for source-tree
// checks when the generated header is unavailable.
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
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace GameWIP::Input::Types
{
    /// @brief Metadata returned after publishing one coherent frame.
    struct CaptureInfo
    {
        std::uint64_t captureSequence = 0;     ///< Sequence of the published frame.
        std::uint64_t droppedEvents = 0;       ///< Input events lost before the published frame.
        std::uint64_t droppedObservations = 0; ///< Backend observations lost before the published frame.
        bool discontinuity = false;            ///< Whether the published interval was discontinuous.
    };

    /// @brief Status and metadata returned by one frame capture.
    using CaptureResult = GameWIP::Status::Types::Result<CaptureInfo>;

    /// @brief Point at which a decoder failed during an Input session.
    enum class DecoderFailureStage : std::uint8_t
    {
        Start,        ///< Decoder session startup failed.
        ProcessBatch, ///< Decoder callback failed while processing a batch.
        Writer        ///< Decoder writer rejected a proposal during batch processing.
    };

    /// @brief One decoder failure retained for the current Input session.
    struct DecoderFailureInfo
    {
        std::string_view decoderId{};                                  ///< Registered decoder identifier, borrowed from System.
        DecoderFailureStage stage = DecoderFailureStage::ProcessBatch; ///< Failure stage.
        GameWIP::Status::Types::Status status{};                       ///< Portable cause and optional diagnostic detail.
    };

    /// @brief One aggregated reason a backend or producer report was rejected.
    struct InvalidReportFailureInfo
    {
        std::optional<Types::BackendKind> backend{}; ///< Backend responsible, when known.
        std::optional<Types::DeviceId> device{};     ///< Device associated with the report, when known.
        std::string_view context{};                  ///< Static explanation owned by the Input implementation.
        GameWIP::Status::Types::Status status{};     ///< Portable cause and optional native error code.
        std::uint64_t occurrences = 0;               ///< Number of matching failures in the session.
    };

    /// @brief One aggregated runtime failure reported by an input backend.
    struct BackendFailureInfo
    {
        std::optional<Types::BackendKind> backend{}; ///< Backend responsible, when known.
        std::optional<Types::DeviceId> device{};     ///< Device associated with the failure, when known.
        std::string_view context{};                  ///< Static explanation owned by the Input implementation.
        GameWIP::Status::Types::Status status{};     ///< Portable cause and optional native diagnostic.
        std::uint64_t occurrences = 0;               ///< Number of matching failures in the session.
        bool recoveredByFallback = false;            ///< Whether another active route still supplies the affected input reports.
    };
} // namespace GameWIP::Input::Types

namespace GameWIP::Input
{
    class Decoder;
    struct DecoderOptions;

    namespace Internal
    {
        struct SystemState;
    }

    namespace Platform::Win32
    {
        class Attachment;
    }

    namespace Synthetic
    {
        class Source;
    }

    /// @brief Owner-thread-affine input acquisition owner.
    /// @details A System starts closed. The thread that successfully opens it
    /// owns all mutable operations and borrowed metadata views until close.
    /// The portable core does not create a worker thread.
    class System final
    {
    public:
        // ------------------------------------------------------------
        // Session lifecycle
        // ------------------------------------------------------------

        /// @brief Creates a closed input system.
        INPUT_EXPORT System() noexcept;

        /// @brief Closes the system as a best-effort cleanup operation.
        /// @details If native callback shutdown cannot be confirmed, retains session state rather than free memory a callback may still use.
        /// Call close explicitly to observe or retry cleanup failures.
        INPUT_EXPORT ~System() noexcept;

        System(const System &) = delete;

        System &operator=(const System &) = delete;

        System(System &&) = delete;

        System &operator=(System &&) = delete;

        /// @brief Opens an owner-thread-affine capture session.
        /// @param configuration Open-time behavior and bounded queue capacities.
        /// @details If startup cleanup also fails, returns the cleanup error and leaves a closing session that can be retried with close().
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> open(const Types::Configuration &configuration = {}) noexcept;

        /// @brief Registers an optional device decoder before opening the system.
        /// @param id Stable decoder identifier used to namespace its controls.
        /// @param decoder Decoder implementation.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> addDecoder(std::string_view id, std::unique_ptr<Decoder> decoder) noexcept;
        /// @brief Registers a decoder with per-session options.
        /// @param id Stable decoder identifier used to namespace its controls.
        /// @param decoder Decoder implementation.
        /// @param options Raw-report access and proposal limits.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> addDecoder(
            std::string_view id,
            std::unique_ptr<Decoder> decoder,
            const DecoderOptions &options) noexcept;

        /// @brief Closes the current capture session.
        /// @details If a provider cannot confirm shutdown, the session remains open but rejects operations; call close again to retry cleanup.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> close() noexcept;

        /// @brief Reports whether the capture session still owns provider resources.
        /// @return `true` from successful open until provider cleanup completes.
        [[nodiscard]] INPUT_EXPORT bool isOpen() const noexcept;

        /// @brief Reports whether the current thread may perform open-session operations.
        /// @return `true` only for the owner thread while the session is not closing.
        [[nodiscard]] INPUT_EXPORT bool ownedByCurrentThread() const noexcept;

        // ------------------------------------------------------------
        // Frame capture
        // ------------------------------------------------------------

        /// @brief Publishes a coherent state and event snapshot.
        /// @param destination Caller-owned frame replaced only after a successful capture.
        /// @return Capture metadata on success.
        /// @details The operation clears interval events and transition counters
        /// only after the destination has been published successfully. On
        /// failure, destination remains unchanged.
        [[nodiscard]] INPUT_EXPORT Types::CaptureResult capture(Types::Frame &destination) noexcept;

        // ------------------------------------------------------------
        // Device descriptors and health
        // ------------------------------------------------------------

        /// @brief Borrows all device descriptors known during the current open session.
        /// @return Read-only span owned by the System.
        /// @note The span is invalidated by the next mutating System or producer operation.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<std::span<const Types::DeviceInfo>> devices() const noexcept;

        /// @brief Borrows one known device descriptor.
        /// @param id Runtime device identity to find.
        /// @return Borrowed descriptor, or NotFound when absent.
        /// @note The pointer is invalidated by the next mutating System or producer operation.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<const Types::DeviceInfo *> findDevice(Types::DeviceId id) const noexcept;

        /// @brief Borrows one element descriptor.
        /// @param id Runtime element identity to find.
        /// @return Borrowed descriptor, or NotFound when absent.
        /// @note The pointer is invalidated by the next mutating System or producer operation.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<const Types::ElementInfo *> findElement(Types::ElementId id) const noexcept;

        /// @brief Copies health counters accumulated during the current open session.
        /// @return A copy of health counters.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<Types::Health> health() const noexcept;

        /// @brief Copies the current status of supported platform input backends.
        /// @return One status per supported backend in the open session.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> backends() const noexcept;

        /// @brief Borrows aggregated backend failures recorded during the current open session.
        /// @return Up to 256 aggregated backend failure reasons.
        /// @note The span is owned by System and remains stable until close. Repeated retained reasons increase their occurrence count; failures
        /// whose details are not retained increase `Health::totalBackendFailureDetailsOmitted`.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<std::span<const Types::BackendFailureInfo>> backendFailures() const noexcept;

        /// @brief Borrows decoder failures recorded during the current open session.
        /// @return One record for each decoder disabled after a failure, in failure order.
        /// @note The span is owned by System and is invalidated by close. Call again to observe failures added later in the session.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<std::span<const Types::DecoderFailureInfo>> decoderFailures() const noexcept;

        /// @brief Borrows the registered name for a decoder identity stored on an element.
        /// @param id Decoder identity from an element descriptor.
        /// @return Registered name, or NotFound when the identity is unknown.
        /// @note Requires an open session on its owner thread. The view is owned by System and remains valid until another decoder is registered
        /// or System is destroyed.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<std::string_view> decoderName(Types::DecoderId id) const noexcept;

        /// @brief Borrows aggregated invalid-report reasons recorded during the current open session.
        /// @return Up to 256 records, aggregated by backend, device, cause, and context.
        /// @note The span is owned by System and remains stable until close. Repeated retained reasons increase their occurrence count; reports
        /// whose details are not retained increase `Health::totalInvalidReportDetailsOmitted`. Storage is allocated only after the first invalid
        /// report.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<std::span<const Types::InvalidReportFailureInfo>> invalidReportFailures()
            const noexcept;

        /// @brief Copies one device descriptor into caller-owned storage.
        /// @param id Runtime device identity to copy.
        /// @return An independent descriptor copy.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<Types::DeviceInfo> copyDeviceInfo(Types::DeviceId id) const noexcept;

        // ------------------------------------------------------------
        // Text input
        // ------------------------------------------------------------

        /// @brief Enables or disables future text events for the session.
        /// @param enabled Whether text events should be accepted.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> setTextEnabled(bool enabled) noexcept;

        /// @brief Changes the maximum UTF-8 text retained before the next capture.
        /// @param maximumBytes Positive maximum pending UTF-8 byte count.
        /// @return Operation status.
        /// @note Reducing the limit below currently pending text is rejected without changing the limit.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> setMaximumPendingTextBytes(std::size_t maximumBytes) noexcept;

    private:
        friend class Synthetic::Source;
        friend class Platform::Win32::Attachment;

        std::unique_ptr<Internal::SystemState> impl_{};
    };
} // namespace GameWIP::Input
