/// @file backend_writer.h
/// @brief Shared write path for Input backends.
#pragma once

#include "input/types.h"
#include "status/result.h"

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace GameWIP::Input::Internal
{
    struct SystemState;

    /// @brief Publishes backend observations through the portable Input state.
    class BackendWriter final
    {
    public:
        explicit BackendWriter(SystemState &state) noexcept
            : state_(&state)
        {
        }

        /// @brief Registers a portable device descriptor and its initial controls.
        /// @param descriptor Device, source, and element metadata; assigned IDs are written to its elements.
        /// @param cause Cause reported for the descriptor change.
        /// @return Runtime device identity.
        /// @details Descriptors merge only when both report the same connection-path or device-unique key.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::DeviceId> registerDevice(
            Types::DeviceInfo &descriptor,
            Types::EventCause cause = Types::EventCause::Reported) noexcept;

        /// @brief Finds one registered source within a logical device.
        /// @return Its current index, or a failure if the device or source is absent or ambiguous.
        [[nodiscard]] GameWIP::Status::Types::Result<std::size_t> findSource(
            Types::DeviceId device,
            Types::BackendKind backend,
            std::string_view persistentKey) const noexcept;

        /// @brief Adds or updates one element descriptor on a registered device.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::ElementId> registerElement(
            Types::DeviceId device,
            Types::ElementInfo &element,
            Types::EventCause cause = Types::EventCause::Reported) noexcept;

        /// @brief Removes an element descriptor and invalidates its retained state.
        [[nodiscard]] GameWIP::Status::Types::Status removeElement(
            Types::ElementId elementId,
            Types::EventCause cause = Types::EventCause::SourceChanged) noexcept;

        /// @brief Changes the connection state of every source on one device.
        /// @param id Runtime device identity.
        /// @param connected New connection state.
        /// @param cause Cause reported for the change.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Status setConnected(Types::DeviceId id, bool connected, Types::EventCause cause) noexcept;

        /// @brief Changes one source's connection state and invalidates only its controls.
        [[nodiscard]] GameWIP::Status::Types::Status setSourceConnected(
            Types::DeviceId deviceId,
            std::size_t sourceIndex,
            bool connected,
            Types::EventCause cause) noexcept;

        /// @brief Changes one source's connection state by its stable backend identity.
        [[nodiscard]] GameWIP::Status::Types::Status setSourceConnected(
            Types::DeviceId deviceId,
            Types::BackendKind backend,
            std::string_view persistentKey,
            bool connected,
            Types::EventCause cause) noexcept;

        /// @brief Removes one source and the controls that it exclusively provides.
        [[nodiscard]] GameWIP::Status::Types::Status removeSource(Types::DeviceId device, std::size_t sourceIndex, Types::EventCause cause) noexcept;

        /// @brief Merges devices identified by a decoder while retaining the first device ID.
        [[nodiscard]] GameWIP::Status::Types::Status groupDevices(
            std::span<const Types::DeviceId> devices,
            std::string_view persistentKey,
            Types::IdentityConfidence confidence,
            Types::EventCause cause = Types::EventCause::SourceChanged) noexcept;

        /// @brief Removes a device after invalidating its controls.
        /// @param id Runtime device identity.
        /// @param cause Cause reported for the removal.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Status removeDevice(Types::DeviceId id, Types::EventCause cause) noexcept;

        /// @brief Applies one absolute value or relative numeric delta/Boolean sample to a registered element.
        /// @param id Runtime element identity returned during backend registration.
        /// @param value Typed value reported by the backend.
        /// @param relative Whether value is relative to the prior observation rather than an absolute state.
        /// @param timestamp Optional source timestamp.
        /// @param cause Reason for the observation.
        /// @param publishRepeated Whether an identical absolute value or relative Boolean sample becomes an event.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Status report(
            Types::ElementId id,
            const Types::Value &value,
            bool relative,
            Types::Timestamp timestamp,
            Types::EventCause cause,
            bool publishRepeated) noexcept;

        /// @brief Marks one element unavailable until the backend reports a new value.
        [[nodiscard]] GameWIP::Status::Types::Status invalidate(Types::ElementId id, Types::Timestamp timestamp, Types::EventCause cause) noexcept;

        /// @brief Records dropped backend observations and marks the next frame discontinuous.
        void recordDroppedObservations(std::uint64_t count = 1) noexcept;

        /// @brief Marks the next frame discontinuous after incomplete backend capture.
        void markDiscontinuity() noexcept;

        /// @brief Records one rejected backend observation with portable context.
        void recordInvalidReport(
            GameWIP::Status::Types::Code code,
            std::string_view context,
            Types::BackendKind backend,
            Types::DeviceId device = {}) noexcept;

        /// @brief Records one rejected backend observation with its portable status and diagnostics.
        void recordInvalidReport(
            const GameWIP::Status::Types::Status &status,
            std::string_view context,
            Types::BackendKind backend,
            Types::DeviceId device = {}) noexcept;

        /// @brief Records one backend failure without changing frame completeness.
        /// @details Call `markDiscontinuity` separately when the failure means input was missed.
        void recordBackendFailure(
            Types::BackendKind backend,
            const GameWIP::Status::Types::Status &status,
            std::string_view context,
            std::optional<Types::DeviceId> device = std::nullopt,
            bool recoveredByFallback = false) noexcept;

        /// @brief Retains one bounded raw report and its optional decoded HID fields.
        void appendRawReport(
            Types::DeviceId device,
            Types::BackendKind backend,
            std::string_view sourcePersistentKey,
            std::span<const std::byte> bytes,
            std::span<const Types::HidFieldValue> fields = {}) noexcept;

        /// @brief Reports whether captured raw reports are requested for this session.
        [[nodiscard]] bool capturesRawReports() const noexcept;

        /// @brief Reports whether decoders requested parsed fields beside raw reports.
        [[nodiscard]] bool capturesParsedHidFields() const noexcept;

    private:
        SystemState *state_ = nullptr;
    };
} // namespace GameWIP::Input::Internal
