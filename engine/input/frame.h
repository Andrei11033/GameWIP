/// @file frame.h
/// @brief Caller-owned coherent Input observation snapshot and interval events.
#pragma once

#include "input/types.h"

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
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GameWIP::Input
{
    class System;
}

/// @brief Frame and snapshot types for the GameWIP Input API.
namespace GameWIP::Input::Types
{
    /// @brief One optional native report retained for diagnostics or replay.
    struct RawReport
    {
        // Report source
        DeviceId device{};                            ///< Device that produced the report.
        BackendKind backend = BackendKind::Synthetic; ///< Backend that produced the report.
        std::string sourcePersistentKey{};            ///< Source-specific identity when available.

        // Report data
        Timestamp timestamp{};          ///< Native and portable receipt time.
        std::vector<std::byte> bytes{}; ///< Raw report bytes in backend-defined format.
    };

    /// @brief Caller-owned snapshot of latest source states and logical interval events.
    /// @details A Frame owns storage returned by its accessors. Views remain valid until it changes or is destroyed. Generic StandardIds are
    ///          device-local; use the DeviceId overload when device identity matters.
    class INPUT_EXPORT Frame final
    {
    public:
        // ------------------------------------------------------------
        // Capture metadata
        // ------------------------------------------------------------

        /// @brief Creates an empty frame.
        Frame() = default;

        /// @brief Copies a complete frame and its owned storage.
        Frame(const Frame &) = default;

        /// @brief Assigns a complete frame and its owned storage.
        /// @return This frame.
        Frame &operator=(const Frame &) = default;

        /// @brief Moves a complete frame and its owned storage.
        Frame(Frame &&) noexcept = default;

        /// @brief Moves frame storage into this frame.
        /// @return This frame.
        Frame &operator=(Frame &&) noexcept = default;

        /// @brief Destroys the frame and its owned storage.
        ~Frame() = default;

        /// @brief Returns the capture sequence assigned to this frame.
        /// @return Monotonic capture sequence, or zero for an empty frame.
        [[nodiscard]] std::uint64_t sequence() const noexcept
        {
            return sequence_;
        }

        /// @brief Returns the device-descriptor revision observed at capture.
        /// @return Descriptor revision associated with this frame.
        [[nodiscard]] std::uint64_t deviceRevision() const noexcept
        {
            return deviceRevision_;
        }

        /// @brief Returns the portable capture time.
        /// @return Steady-clock time at which the frame was published.
        [[nodiscard]] Clock::time_point capturedAt() const noexcept
        {
            return capturedAt_;
        }

        /// @brief Reports whether this interval contains a discontinuity.
        /// @return `true` when dropped input, invalid reports, or source recovery may have made the interval incomplete.
        [[nodiscard]] bool discontinuity() const noexcept
        {
            return discontinuity_;
        }

        /// @brief Returns the number of events lost before this frame.
        /// @return Interval event-loss count.
        [[nodiscard]] std::uint64_t droppedEvents() const noexcept
        {
            return droppedEvents_;
        }

        /// @brief Returns the number of backend observations lost before this frame.
        /// @return Interval observation-loss count.
        [[nodiscard]] std::uint64_t droppedObservations() const noexcept
        {
            return droppedObservations_;
        }

        // ------------------------------------------------------------
        // Captured data
        // ------------------------------------------------------------

        /// @brief Returns per-source state in each backend's reported value scale.
        /// @details Relative numeric state contains the current frame's accumulated delta. Use sourceEvents() for each original report.
        /// @return Read-only state span, empty when Configuration::captureSourceDetails is false.
        [[nodiscard]] std::span<const ElementState> states() const noexcept
        {
            return states_;
        }

        /// @brief Returns current aggregate states and interval edges for identified controls.
        /// @details Identical source controls are selected by backend priority, with backend registration order breaking ties. Absolute values are
        /// normalized to their declared [0, 1] or [-1, 1] range when metadata supports it; relative values and physical units retain their source
        /// scale. Capture is opt-in through Configuration::captureControlStates. Source-scale state and individual reports require
        /// Configuration::captureSourceDetails.
        /// @return Read-only aggregate control-state span, empty when control-state capture is disabled.
        [[nodiscard]] std::span<const ControlState> controlStates() const noexcept
        {
            return controlStates_;
        }

        /// @brief Returns logical events since the previous capture.
        /// @details Identified Boolean controls and numeric controls are published once per logical control and reporting mode. Boolean values
        /// combine active sources; numeric values use the highest-priority valid backend and relative reports from that source are accumulated for
        /// this frame. Absolute values with a supported declared transform use their normalized presentation. Standard identity takes precedence
        /// over HID identity.
        /// Events without a reliable identity remain source-specific. Exact source observations are available through sourceEvents() only when
        /// Configuration::captureSourceDetails is enabled.
        /// @return Read-only logical event span in sequence order.
        [[nodiscard]] std::span<const Event> events() const noexcept
        {
            return events_;
        }

        /// @brief Returns per-source observations when source details were requested at open.
        /// @details This view preserves individual backend reports and source invalidations that were folded into logical events().
        /// @return Read-only observation span, empty when Configuration::captureSourceDetails is false.
        [[nodiscard]] std::span<const Event> sourceEvents() const noexcept
        {
            return sourceEvents_;
        }

        /// @brief Returns the compact device inventory captured with this frame.
        /// @details Use System::devices() for full descriptors, names, source lists, and control descriptors.
        /// @return Read-only device-state span, captured by default and empty when Configuration::captureDeviceStates is false.
        [[nodiscard]] std::span<const DeviceState> deviceStates() const noexcept
        {
            return deviceStates_;
        }

        /// @brief Returns a lazy, allocation-free view of devices matching every requested category bit.
        /// @param categories One category or a mask of categories that must all be present.
        /// @return Range over matching device states, valid while this frame is unchanged. `DeviceCategory::None` matches every device.
        [[nodiscard]] auto devices(DeviceCategory categories) const noexcept
        {
            return std::views::filter(
                std::span<const DeviceState>{deviceStates_},
                [categories](const DeviceState &device)
                {
                    return categories == DeviceCategory::None || hasCategory(device.categories, categories);
                });
        }

        /// @brief Returns retained native reports.
        /// @return Read-only raw-report span, empty when raw capture is disabled or no report was retained.
        [[nodiscard]] std::span<const RawReport> rawReports() const noexcept
        {
            return rawReports_;
        }

        /// @brief Returns committed text observed since the previous capture.
        /// @return UTF-8 text view valid while this frame is unchanged.
        [[nodiscard]] std::string_view textUtf8() const noexcept
        {
            return textUtf8_;
        }

        // ------------------------------------------------------------
        // State queries
        // ------------------------------------------------------------

        // No-device StandardId queries span semantic controls across devices; Generic IDs require a DeviceId.

        /// @brief Finds the latest state for a runtime element ID.
        /// @param id Element ID to find.
        /// @return Pointer into this frame, or null when the ID is absent.
        [[nodiscard]] const ElementState *state(ElementId id) const noexcept;

        /// @brief Finds the compact device state captured for one logical device.
        /// @param id Logical device identity to find.
        /// @return Pointer into this frame, or null when the device is absent.
        [[nodiscard]] const DeviceState *findDeviceState(DeviceId id) const noexcept;

        /// @brief Finds one identified logical control state on one device.
        /// @param device Logical device identity.
        /// @param identity Standard or HID identity to find.
        /// @return Pointer into this frame, or null when control-state capture is disabled or no matching state exists.
        [[nodiscard]] const ControlState *findControlState(DeviceId device, ControlIdentity identity) const noexcept;

        /// @brief Returns a lazy, allocation-free view of identified controls on one logical device.
        /// @param device Logical device identity to filter.
        /// @return Range over matching control states; empty when control-state capture is disabled.
        [[nodiscard]] auto controlStates(DeviceId device) const noexcept
        {
            return std::views::filter(
                std::span<const ControlState>{controlStates_},
                [device](const ControlState &state)
                {
                    return state.device == device;
                });
        }

        /// @brief Finds the source-scale state value for a runtime element ID.
        /// @param id Element ID to find.
        /// @return Pointer into this frame, or null when source details were not captured or the ID is absent.
        [[nodiscard]] const Value *value(ElementId id) const noexcept;

        /// @brief Returns one numeric component from a captured source-scale state value.
        /// @param id Component identity and zero-based index.
        /// @return Numeric component, or no value for a nonnumeric or out-of-range component.
        [[nodiscard]] std::optional<Scalar> component(ComponentId id) const noexcept;

        /// @brief Reports whether an element changed during this frame interval.
        /// @param id Element ID to inspect.
        /// @return `true` when at least one observed value change occurred.
        [[nodiscard]] bool wasChanged(ElementId id) const noexcept;

        /// @brief Returns the number of observed value changes for an element.
        /// @param id Element ID to inspect.
        /// @return Change count, or zero when the ID is absent or unchanged.
        [[nodiscard]] std::uint32_t changeCount(ElementId id) const noexcept;

        /// @brief Reports whether a numeric component changed during this frame interval.
        /// @param id Component identity and zero-based index.
        /// @return `true` when at least one observed component change occurred.
        [[nodiscard]] bool wasChanged(ComponentId id) const noexcept;

        /// @brief Returns the number of observed changes for a numeric component.
        /// @param id Component identity and zero-based index.
        /// @return Change count, or zero when the component is absent or unchanged.
        [[nodiscard]] std::uint32_t changeCount(ComponentId id) const noexcept;

        /// @brief Returns a source-value delta for absolute values or this frame's accumulated numeric relative delta.
        /// @param id Component identity and zero-based index.
        /// @return Source-scale component delta, or no value when source details or a known absolute baseline are unavailable.
        [[nodiscard]] std::optional<Scalar> componentDelta(ComponentId id) const noexcept;

        /// @brief Reports whether a valid absolute Boolean element is currently true.
        /// @param id Element ID to inspect.
        /// @return `true` only for a valid absolute Boolean state that is true; source details must be enabled.
        [[nodiscard]] bool isDown(ElementId id) const noexcept;

        /// @brief Reports whether a semantic standard Boolean control is active on any logical device.
        /// @param control Standard control identity to inspect.
        /// @return `true` when any captured logical device state is active; enable Configuration::captureControlStates. Device-local generic
        ///         identities require the overload that takes a DeviceId.
        [[nodiscard]] bool isDown(StandardId control) const noexcept;

        /// @brief Reports whether a semantic standard or HID Boolean control is active on any logical device.
        /// @param identity Standard or HID control identity.
        /// @return `true` when any captured logical device state is active; enable Configuration::captureControlStates. Device-local generic
        ///         identities require the overload that takes a DeviceId.
        [[nodiscard]] bool isDown(ControlIdentity identity) const noexcept;

        /// @brief Reports whether a standard Boolean control is active on one logical device.
        /// @param device Logical device identity.
        /// @param control Standard control identity to inspect.
        /// @return `true` when the captured state is active; enable Configuration::captureControlStates.
        [[nodiscard]] bool isDown(DeviceId device, StandardId control) const noexcept;

        /// @brief Reports whether an identified Boolean control is active on one logical device.
        /// @param device Logical device identity.
        /// @param identity Standard or HID control identity.
        /// @return `true` when the captured state is active; enable Configuration::captureControlStates.
        [[nodiscard]] bool isDown(DeviceId device, ControlIdentity identity) const noexcept;

        /// @brief Reports whether a boolean element changed from false to true in this interval.
        /// @param id Element ID to inspect.
        /// @return `true` when at least one false-to-true transition occurred.
        [[nodiscard]] bool wasPressed(ElementId id) const noexcept;

        /// @brief Reports whether any logical device had an aggregate press for a standard control in this interval.
        /// @param control Standard control identity to inspect.
        /// @return `true` when at least one device changed from inactive to active.
        [[nodiscard]] bool wasPressed(StandardId control) const noexcept;

        /// @brief Reports whether any logical device had an aggregate press for an identified control in this interval.
        /// @param identity Standard or HID control identity.
        /// @return `true` when at least one device changed from inactive to active.
        [[nodiscard]] bool wasPressed(ControlIdentity identity) const noexcept;

        /// @brief Reports whether one logical device had an aggregate press for a standard control in this interval.
        /// @param device Logical device identity.
        /// @param control Standard control identity to inspect.
        /// @return `true` when that device changed from inactive to active.
        [[nodiscard]] bool wasPressed(DeviceId device, StandardId control) const noexcept;

        /// @brief Reports whether one logical device had an aggregate press for an identified control in this interval.
        /// @param device Logical device identity.
        /// @param identity Standard or HID control identity.
        /// @return `true` when that device changed from inactive to active.
        [[nodiscard]] bool wasPressed(DeviceId device, ControlIdentity identity) const noexcept;

        /// @brief Reports whether a boolean element changed from true to false in this interval.
        /// @param id Element ID to inspect.
        /// @return `true` when at least one true-to-false transition occurred.
        [[nodiscard]] bool wasReleased(ElementId id) const noexcept;

        /// @brief Reports whether any logical device had an aggregate release for a standard control in this interval.
        /// @param control Standard control identity to inspect.
        /// @return `true` when at least one device changed from active to inactive.
        [[nodiscard]] bool wasReleased(StandardId control) const noexcept;

        /// @brief Reports whether any logical device had an aggregate release for an identified control in this interval.
        /// @param identity Standard or HID control identity.
        /// @return `true` when at least one device changed from active to inactive.
        [[nodiscard]] bool wasReleased(ControlIdentity identity) const noexcept;

        /// @brief Reports whether one logical device had an aggregate release for a standard control in this interval.
        /// @param device Logical device identity.
        /// @param control Standard control identity to inspect.
        /// @return `true` when that device changed from active to inactive.
        [[nodiscard]] bool wasReleased(DeviceId device, StandardId control) const noexcept;

        /// @brief Reports whether one logical device had an aggregate release for an identified control in this interval.
        /// @param device Logical device identity.
        /// @param identity Standard or HID control identity.
        /// @return `true` when that device changed from active to inactive.
        [[nodiscard]] bool wasReleased(DeviceId device, ControlIdentity identity) const noexcept;

        /// @brief Returns the number of boolean press transitions in this interval.
        /// @param id Element ID to inspect.
        /// @return Press transition count, or zero when the ID is absent or non-boolean.
        [[nodiscard]] std::uint32_t pressCount(ElementId id) const noexcept;

        /// @brief Returns aggregate press transitions for a standard control across logical devices.
        /// @param control Standard control identity to inspect.
        /// @return Aggregate press transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t pressCount(StandardId control) const noexcept;

        /// @brief Returns aggregate press transitions for an identified control across logical devices.
        /// @param identity Standard or HID control identity.
        /// @return Aggregate press transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t pressCount(ControlIdentity identity) const noexcept;

        /// @brief Returns aggregate press transitions for one device-standard control pair.
        /// @param device Logical device identity.
        /// @param control Standard control identity to inspect.
        /// @return Press transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t pressCount(DeviceId device, StandardId control) const noexcept;

        /// @brief Returns aggregate press transitions for one device-control pair.
        /// @param device Logical device identity.
        /// @param identity Standard or HID control identity.
        /// @return Press transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t pressCount(DeviceId device, ControlIdentity identity) const noexcept;

        /// @brief Returns the number of boolean release transitions in this interval.
        /// @param id Element ID to inspect.
        /// @return Release transition count, or zero when the ID is absent or non-boolean.
        [[nodiscard]] std::uint32_t releaseCount(ElementId id) const noexcept;

        /// @brief Returns aggregate release transitions for a standard control across logical devices.
        /// @param control Standard control identity to inspect.
        /// @return Aggregate release transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t releaseCount(StandardId control) const noexcept;

        /// @brief Returns aggregate release transitions for an identified control across logical devices.
        /// @param identity Standard or HID control identity.
        /// @return Aggregate release transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t releaseCount(ControlIdentity identity) const noexcept;

        /// @brief Returns aggregate release transitions for one device-standard control pair.
        /// @param device Logical device identity.
        /// @param control Standard control identity to inspect.
        /// @return Release transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t releaseCount(DeviceId device, StandardId control) const noexcept;

        /// @brief Returns aggregate release transitions for one device-control pair.
        /// @param device Logical device identity.
        /// @param identity Standard or HID control identity.
        /// @return Release transitions retained in events(); no state snapshot is required.
        [[nodiscard]] std::uint32_t releaseCount(DeviceId device, ControlIdentity identity) const noexcept;

    private:
        friend class GameWIP::Input::System;

        // Change summaries
        struct ElementChangeSummary
        {
            std::uint32_t changeCount = 0;
        };

        struct ComponentChangeSummary
        {
            Scalar delta{};
            std::uint32_t changeCount = 0;
            bool deltaKnown = false;
            bool baselineCaptured = false;
        };

        void reserveChangeSummaryStorage(std::size_t stateCount, std::size_t componentCount);
        void buildChangeSummaries(std::span<const ElementState> states, std::span<const Event> events) noexcept;

        [[nodiscard]] const ComponentChangeSummary *componentChange(ComponentId id) const noexcept;

        // Capture metadata
        std::uint64_t sequence_ = 0;
        std::uint64_t deviceRevision_ = 0;
        Clock::time_point capturedAt_{};
        bool discontinuity_ = false;
        std::uint64_t droppedEvents_ = 0;
        std::uint64_t droppedObservations_ = 0;

        // Captured data
        std::vector<ElementState> states_{};
        std::vector<Event> events_{};
        std::vector<Event> sourceEvents_{};
        std::vector<DeviceState> deviceStates_{};
        std::vector<ControlState> controlStates_{};
        std::vector<RawReport> rawReports_{};
        std::string textUtf8_{};

        // Precomputed interval changes
        std::vector<ElementChangeSummary> elementChanges_{};
        std::vector<std::size_t> componentOffsets_{};
        std::vector<ComponentChangeSummary> componentChanges_{};
    };
} // namespace GameWIP::Input::Types
