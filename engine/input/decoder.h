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
    /// Backend references and descriptor views
    /// ------------------------------------------------------------

    /// @brief Session-scoped reference to one backend source.
    struct BackendSourceRef
    {
        std::uint64_t value = 0; ///< Opaque reference assigned for the active System session.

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

        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return source.isValid() && slot != 0;
        }

        friend constexpr bool operator==(BackendElementRef, BackendElementRef) noexcept = default;
    };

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
        Types::DeviceOrigin origin = Types::DeviceOrigin::Physical;                     ///< Origin reported by the backend.
        Types::BackendKind backend = Types::BackendKind::Synthetic;                     ///< Backend that owns the source.
        std::string_view backendName{};                                                 ///< Backend-specific source label.
        std::string_view name{};                                                        ///< Human-readable device name.
        std::string_view manufacturer{};                                                ///< Human-readable manufacturer.
        std::string_view persistentKey{};                                               ///< Stable backend identity when available.
        Types::IdentityConfidence identityConfidence = Types::IdentityConfidence::None; ///< Backend identity confidence.
        std::optional<std::uint16_t> vendorId{};                                        ///< Vendor identifier when available.
        std::optional<std::uint16_t> productId{};                                       ///< Product identifier when available.
        bool connected = true;                                                          ///< Whether the source is connected.
    };

    /// @brief Borrowed backend control metadata.
    struct ElementDescriptorView
    {
        std::string_view name{};                                                   ///< Human-readable control name.
        std::string_view persistentKey{};                                          ///< Backend control identity when available.
        Types::ControlIdentity identity{};                                         ///< Standard or canonical HID identity.
        Types::ValueKind kind = Types::ValueKind::None;                            ///< Reported value type.
        Types::ReportingMode reporting = Types::ReportingMode::Absolute;           ///< Absolute state or relative delta.
        std::span<const Types::ComponentInfo> components{};                        ///< Component metadata in index order.
        Types::ValueProvenance provenance = Types::ValueProvenance::NativeDecoded; ///< How the value was produced.
    };

    /// @brief One backend source descriptor change.
    struct SourceChangeView
    {
        DescriptorChange change = DescriptorChange::Added; ///< Descriptor change kind.
        BackendSourceRef source{};                         ///< Stable session source reference.
        SourceDescriptorView descriptor{};                 ///< Current or removed descriptor.
    };

    /// @brief One backend control descriptor change.
    struct ElementChangeView
    {
        DescriptorChange change = DescriptorChange::Added; ///< Descriptor change kind.
        BackendElementRef element{};                       ///< Stable session control reference.
        ElementDescriptorView descriptor{};                ///< Current or removed descriptor.
    };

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
        std::uint64_t sequence = 0;                            ///< Input event sequence.
        BackendElementRef element{};                           ///< Observed backend control.
        ObservationKind kind = ObservationKind::Value;         ///< Value, repeat, or invalidation.
        Types::Value value{};                                  ///< Current or reported value.
        Types::Value previousValue{};                          ///< Prior value when previousKnown is true.
        Types::Timestamp timestamp{};                          ///< Backend observation time.
        Types::EventCause cause = Types::EventCause::Reported; ///< Reason for the observation.
        bool previousKnown = false;                            ///< Whether previousValue is a known baseline.
    };

    /// @brief One opt-in raw backend report.
    struct RawReportView
    {
        BackendSourceRef source{};                                  ///< Source that produced the report.
        Types::BackendKind backend = Types::BackendKind::Synthetic; ///< Backend that produced the report.
        Types::Timestamp timestamp{};                               ///< Report receipt time.
        std::span<const std::byte> bytes{};                         ///< Borrowed backend-defined bytes.
    };

    /// @brief Borrowed descriptor and observation batch for one callback.
    struct DecoderBatchView
    {
        std::span<const SourceChangeView> sources{};     ///< Changed backend sources.
        std::span<const ElementChangeView> elements{};   ///< Changed backend controls.
        std::span<const ObservationView> observations{}; ///< Values observed since the last capture.
        std::span<const RawReportView> rawReports{};     ///< Opted-in backend reports.
        bool immediate = false;                          ///< Descriptor batch delivered during attach or hotplug.
        bool discontinuity = false;                      ///< Whether the interval may be incomplete.
    };

    namespace Internal
    {
        class DecoderManager;
        struct DecoderWriterState;
    } // namespace Internal

    /// @brief Collects device grouping and decoded control proposals.
    class INPUT_EXPORT DecoderWriter final
    {
    public:
        /// @brief Groups sources identified as the same physical device.
        /// @param localDeviceKey Stable decoder-local identity for the physical device.
        /// @param sources Backend sources that belong to that device.
        /// @param confidence Identity confidence assigned by the decoder.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> groupSources(
            std::string_view localDeviceKey,
            std::span<const BackendSourceRef> sources,
            Types::IdentityConfidence confidence) noexcept;

        /// @brief Adds a decoded control to an existing backend source.
        /// @param source Source that owns the decoded control.
        /// @param localKey Stable decoder-local control key.
        /// @param descriptor Control metadata and reporting mode.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> addElement(
            BackendSourceRef source,
            std::string_view localKey,
            const ElementDescriptorView &descriptor) noexcept;

        /// @brief Removes a control previously added by this decoder.
        /// @param source Source that owns the control.
        /// @param localKey Key passed to addElement.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> removeElement(BackendSourceRef source, std::string_view localKey) noexcept;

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

    private:
        friend class Internal::DecoderManager;
        explicit DecoderWriter(Internal::DecoderWriterState &state) noexcept;
        DecoderWriter(const DecoderWriter &) = delete;
        DecoderWriter &operator=(const DecoderWriter &) = delete;
        DecoderWriter(DecoderWriter &&) = delete;
        DecoderWriter &operator=(DecoderWriter &&) = delete;
        Internal::DecoderWriterState *state_ = nullptr;
    };

    /// @brief Per-decoder resource and proposal limits.
    struct DecoderOptions
    {
        bool rawReports = false;            ///< Whether raw backend reports are delivered.
        std::size_t maximumProposals = 256; ///< Maximum proposals accepted from one callback.
    };

    /// @brief Optional device-specific decoder invoked by an Input system.
    class INPUT_EXPORT Decoder
    {
    public:
        virtual ~Decoder() = default;

        /// @brief Starts the decoder for a new Input session.
        /// @return Startup status. A failure disables this decoder for the session.
        [[nodiscard]] virtual GameWIP::Status::Types::Result<void> start() noexcept;

        /// @brief Inspects backend data and proposes device-specific decoded controls.
        /// @param input Borrowed backend descriptors, observations, and opted-in raw reports.
        /// @param output Writer that collects changes for Input to apply after callbacks finish.
        /// @return Operation status. A failure disables this decoder for the session.
        [[nodiscard]] virtual GameWIP::Status::Types::Result<void> processBatch(const DecoderBatchView &input, DecoderWriter &output) noexcept = 0;

        /// @brief Stops the decoder after session close or a decoder failure.
        virtual void stop() noexcept;
    };

} // namespace GameWIP::Input
