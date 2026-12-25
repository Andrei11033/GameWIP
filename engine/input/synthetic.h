/// @file synthetic.h
/// @brief Optional public virtual-device producer for deterministic tests.
#pragma once

#include "input/system.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GameWIP::Input::Internal
{
    struct SyntheticSourceState;
} // namespace GameWIP::Input::Internal

namespace GameWIP::Input::Types
{
    /// @brief Description used to create one synthetic element.
    struct SyntheticElementDescription
    {
        std::string name{};                                 ///< Human-readable UTF-8 element name.
        std::string persistentKey{};                        ///< Stable binding key within the synthetic source.
        ControlIdentity identity{};                         ///< Optional standard or canonical HID identity.
        ControlCategory categories = ControlCategory::None; ///< Optional known control categories.
        ControlKind controlKind = ControlKind::Unknown;     ///< Optional explicit generic control class.
        ValueKind kind = ValueKind::None;                   ///< Typed value kind.
        ReportingMode reporting = ReportingMode::Absolute;  ///< Absolute state or relative numeric delta/Boolean sample.
        std::vector<ComponentInfo> components{};            ///< Optional component metadata; defaults are generated when empty.
    };

    /// @brief Description used to create one synthetic device.
    struct SyntheticDeviceDescription
    {
        std::string name{};                                                    ///< Human-readable UTF-8 device name.
        std::string persistentKey{};                                           ///< Stable binding key for the synthetic device.
        std::vector<SyntheticElementDescription> elements{};                   ///< Elements exposed by the device.
        IdentityConfidence identityConfidence = IdentityConfidence::ModelOnly; ///< Confidence supplied for the device key.
    };
} // namespace GameWIP::Input::Types

namespace GameWIP::Input::Synthetic
{
    /// @brief Explicit virtual-device producer for deterministic tests and API exploration.
    /// @details A Source is attached to one open System and must be used from
    /// that System's owner thread. It never appears implicitly and marks all
    /// published values with Synthetic provenance.
    class Source final
    {
    public:
        // ------------------------------------------------------------
        // Source lifecycle
        // ------------------------------------------------------------

        /// @brief Creates a detached synthetic source.
        INPUT_EXPORT Source() noexcept;

        /// @brief Detaches the source as a best-effort cleanup operation.
        /// @details Explicit detach is preferred when the status matters. A source destroyed on the wrong thread cannot mutate the attached System.
        INPUT_EXPORT ~Source() noexcept;

        Source(const Source &) = delete;

        Source &operator=(const Source &) = delete;

        Source(Source &&) = delete;

        Source &operator=(Source &&) = delete;

        // ------------------------------------------------------------
        // Device registration
        // ------------------------------------------------------------

        /// @brief Attaches this source to one open System.
        /// @param system Open owner-thread-affine System.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> attach(System &system) noexcept;

        /// @brief Removes all synthetic devices and detaches from the System.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> detach() noexcept;

        /// @brief Creates one virtual device from a descriptor.
        /// @param description Device and element metadata to publish.
        /// @return The new runtime device identity.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<Types::DeviceId> addDevice(
            const Types::SyntheticDeviceDescription &description) noexcept;

        /// @brief Finds one control owned by a synthetic device using its descriptor key.
        /// @param device Runtime device identity returned by addDevice.
        /// @param persistentKey Stable element key from the synthetic descriptor.
        /// @return Runtime element identity, including when a decoder hides the native element from public device descriptors.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<Types::ElementId> findElement(
            Types::DeviceId device,
            std::string_view persistentKey) const noexcept;

        /// @brief Disconnects one virtual device owned by this source.
        /// @param device Runtime device identity to remove.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> removeDevice(Types::DeviceId device) noexcept;

        // ------------------------------------------------------------
        // Value observations
        // ------------------------------------------------------------

        /// @brief Publishes an observation for one element.
        /// @param element Runtime element identity to update.
        /// @param value Absolute value or relative numeric delta/Boolean sample, as selected by the descriptor.
        /// @param when Optional observation timestamp; zero uses the portable clock.
        /// @return Operation status.
        /// @details Absolute elements replace their value. Relative numeric elements accumulate within the frame; relative Boolean elements
        ///          retain the latest sample and report changes between samples.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> setValue(
            Types::ElementId element,
            const Types::Value &value,
            Types::Timestamp when = {}) noexcept;

        /// @brief Publishes an observation attributed to one runtime input surface.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> setValue(
            Types::ElementId element,
            const Types::Value &value,
            Types::SurfaceId surface,
            Types::Timestamp when = {}) noexcept;

        /// @brief Replaces an absolute element value.
        /// @param element Runtime element identity to update.
        /// @param value Typed value matching an absolute element descriptor.
        /// @param when Optional observation timestamp; zero uses the portable clock.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> setAbsoluteValue(
            Types::ElementId element,
            const Types::Value &value,
            Types::Timestamp when = {}) noexcept;

        /// @brief Replaces an absolute value and attributes it to one runtime input surface.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> setAbsoluteValue(
            Types::ElementId element,
            const Types::Value &value,
            Types::SurfaceId surface,
            Types::Timestamp when = {}) noexcept;

        /// @brief Adds a relative numeric delta or reports a relative Boolean sample for the current frame.
        /// @param element Runtime element identity to update.
        /// @param delta Typed delta/sample matching a relative element descriptor.
        /// @param when Optional observation timestamp; zero uses the portable clock.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> addRelativeDelta(
            Types::ElementId element,
            const Types::Value &delta,
            Types::Timestamp when = {}) noexcept;

        /// @brief Adds a relative value and attributes it to one runtime input surface.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> addRelativeDelta(
            Types::ElementId element,
            const Types::Value &delta,
            Types::SurfaceId surface,
            Types::Timestamp when = {}) noexcept;

        /// @brief Publishes a repeated report without creating a boolean edge.
        /// @param element Runtime element identity to repeat.
        /// @param when Optional observation timestamp; zero uses the portable clock.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> repeat(Types::ElementId element, Types::Timestamp when = {}) noexcept;

        /// @brief Marks an element unavailable without manufacturing a value transition.
        /// @param element Runtime element identity to invalidate.
        /// @param when Optional observation timestamp; zero uses the portable clock.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> invalidate(Types::ElementId element, Types::Timestamp when = {}) noexcept;

        /// @brief Marks an element unavailable on one runtime surface.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> invalidate(
            Types::ElementId element,
            Types::SurfaceId surface,
            Types::Timestamp when = {}) noexcept;

        /// @brief Marks the next captured frame as potentially incomplete.
        /// @details Useful for simulating source loss and testing consumer recovery without discarding a value observation.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> markDiscontinuity() noexcept;

        // ------------------------------------------------------------
        // Text input
        // ------------------------------------------------------------

        /// @brief Commits validated UTF-8 text to a synthetic surface.
        /// @param surface Nonzero runtime surface identity.
        /// @param utf8 UTF-8 text to append to the current frame.
        /// @param when Optional observation timestamp; zero uses the portable clock.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> commitText(
            Types::SurfaceId surface,
            std::string_view utf8,
            Types::Timestamp when = {}) noexcept;

    private:
        [[nodiscard]] GameWIP::Status::Types::Status attachStatus(System &system) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status detachStatus() noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status addDeviceStatus(
            const Types::SyntheticDeviceDescription &description,
            Types::DeviceId &outDevice) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status findElementStatus(
            Types::DeviceId device,
            std::string_view persistentKey,
            Types::ElementId &outElement) const noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status removeDeviceStatus(Types::DeviceId device) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status setValueStatus(
            Types::ElementId element,
            const Types::Value &value,
            Types::Timestamp when) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status setAbsoluteValueStatus(
            Types::ElementId element,
            const Types::Value &value,
            Types::Timestamp when) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status addRelativeDeltaStatus(
            Types::ElementId element,
            const Types::Value &delta,
            Types::Timestamp when) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status repeatStatus(Types::ElementId element, Types::Timestamp when) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status invalidateStatus(Types::ElementId element, Types::Timestamp when) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status markDiscontinuityStatus() noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status commitTextStatus(
            Types::SurfaceId surface,
            std::string_view utf8,
            Types::Timestamp when) noexcept;

        [[nodiscard]] GameWIP::Status::Types::Status checkAttached() const noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status publishValue(
            Types::ElementId element,
            const Types::Value &value,
            std::optional<Types::ReportingMode> expectedReporting,
            Types::Timestamp when) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status publishValueOnSurface(
            Types::ElementId element,
            const Types::Value &value,
            std::optional<Types::ReportingMode> expectedReporting,
            Types::SurfaceId surface,
            Types::Timestamp when) noexcept;

        std::unique_ptr<Internal::SyntheticSourceState> impl_{};
    };
} // namespace GameWIP::Input::Synthetic
