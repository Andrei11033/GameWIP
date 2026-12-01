/// @file backend_writer.h
/// @brief Shared write path for Input backends.
#pragma once

#include "input/types.h"
#include "status/result.h"

#include <cstddef>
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

        /// @brief Adds or updates one element descriptor on a registered device.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::ElementId> registerElement(
            Types::DeviceId device,
            Types::ElementInfo &element,
            Types::EventCause cause = Types::EventCause::Reported) noexcept;

        /// @brief Removes an element descriptor and invalidates its retained state.
        [[nodiscard]] GameWIP::Status::Types::Status removeElement(
            Types::ElementId element,
            Types::EventCause cause = Types::EventCause::SourceChanged) noexcept;

        /// @brief Changes the connection state of every source on one device.
        /// @param id Runtime device identity.
        /// @param connected New connection state.
        /// @param cause Cause reported for the change.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Status setConnected(
            Types::DeviceId id,
            bool connected,
            Types::EventCause cause) noexcept;

        /// @brief Changes one source's connection state and invalidates only its controls.
        [[nodiscard]] GameWIP::Status::Types::Status setSourceConnected(
            Types::DeviceId device,
            std::size_t sourceIndex,
            bool connected,
            Types::EventCause cause) noexcept;

        /// @brief Removes one source and the controls that it exclusively provides.
        [[nodiscard]] GameWIP::Status::Types::Status removeSource(
            Types::DeviceId device,
            std::size_t sourceIndex,
            Types::EventCause cause) noexcept;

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

        /// @brief Applies one absolute value or relative delta to a registered element.
        /// @param id Runtime element identity returned during backend registration.
        /// @param value Typed value reported by the backend.
        /// @param relative Whether value is a delta rather than a replacement state.
        /// @param timestamp Optional source timestamp.
        /// @param cause Reason for the observation.
        /// @param publishRepeated Whether an identical absolute report becomes an event.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Status report(
            Types::ElementId id,
            const Types::Value &value,
            bool relative,
            Types::Timestamp timestamp,
            Types::EventCause cause,
            bool publishRepeated) noexcept;

    private:
        SystemState *state_ = nullptr;
    };
} // namespace GameWIP::Input::Internal
