/// @file types.h
/// @brief Public definitions and value types for GameWIP Action.

#pragma once

#include "input/types.h"

#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace GameWIP::Action::Types
{
    /// @brief Floating-point duration used by Action timing options.
    using Seconds = std::chrono::duration<float>;

    /// @brief Limits one Action evaluation to a window surface and optional device-wide input.
    /// @details An invalid surface selects no window-bound input. Device-wide input is
    ///          independently controlled by includeDeviceWide.
    struct UpdateScope
    {
        Input::Types::SurfaceId surface{}; ///< Runtime surface accepted by this update, or invalid for no window-bound input.
        bool includeDeviceWide = true;     ///< Whether events without a surface are accepted.

        friend constexpr bool operator==(UpdateScope, UpdateScope) noexcept = default;
    };

    /// @brief Input value representation used by binding events.
    using InputValue = Input::Types::Value;

    // ------------------------------------------------------------
    // Runtime identities
    // ------------------------------------------------------------

    /// @brief Runtime identity for one action in a Map.
    struct ActionId
    {
        std::uint32_t value = 0; ///< Nonzero map-local identity; zero is invalid.

        /// @brief Returns whether this ID names an action.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return value != 0;
        }

        friend constexpr bool operator==(ActionId, ActionId) noexcept = default;
    };

    /// @brief Runtime identity for one context in a Map.
    struct ContextId
    {
        std::uint32_t value = 0; ///< Nonzero map-local identity; zero is invalid.

        /// @brief Returns whether this ID names a context.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return value != 0;
        }

        friend constexpr bool operator==(ContextId, ContextId) noexcept = default;
    };

    // ------------------------------------------------------------
    // Action and context behavior
    // ------------------------------------------------------------

    /// @brief Value shape produced by an action.
    enum class ActionKind : std::uint8_t
    {
        Button,
        Scalar,
        Vector2,
        Value,
        Text
    };

    /// @brief Destination component for one binding's contribution.
    enum class ActionComponent : std::uint8_t
    {
        Scalar,
        X,
        Y
    };

    /// @brief How an active context combines with other active contexts.
    enum class ContextMode : std::uint8_t
    {
        Overlay,
        Exclusive
    };

    /// @brief Aggregate value and activation rules for an action.
    struct ActionSettings
    {
        bool clampValue = true;           ///< Clamp scalar and vector results to their supported range.
        bool normalizeVector = false;     ///< Normalize a nonzero Vector2 result.
        float activationThreshold = 0.5F; ///< Magnitude required for a scalar or vector action to be active.

        friend constexpr bool operator==(ActionSettings, ActionSettings) noexcept = default;
    };

    // ------------------------------------------------------------
    // Binding types
    // ------------------------------------------------------------

    namespace Binding
    {
        /// @brief Profile-local identity for one editable binding.
        struct Id
        {
            std::uint32_t value = 0; ///< Nonzero profile-local identity; zero is invalid.

            /// @brief Returns whether this ID names a binding.
            [[nodiscard]] constexpr bool isValid() const noexcept
            {
                return value != 0;
            }

            friend constexpr bool operator==(Id, Id) noexcept = default;
        };

        /// @brief Whether an active chord shadows its strict subsets.
        enum class ChordResolution : std::uint8_t
        {
            Independent,
            MostSpecific
        };

        /// @brief Whether chord controls must activate in their listed order.
        enum class ChordOrderPolicy : std::uint8_t
        {
            AnyOrder,
            ListedOrder
        };

        /// @brief Trigger category reported by a binding.
        enum class TriggerKind : std::uint8_t
        {
            Press,
            Release,
            Hold,
            Tap,
            Repeat,
            ValueChanged,
            Text
        };

        /// @brief Current availability and resolution state of a binding.
        enum class Status : std::uint8_t
        {
            Ready,
            Disabled,
            ContextInactive,
            DeviceUnavailable,
            ControlUnavailable,
            WeakIdentity,
            Ambiguous,
            Shadowed
        };

        /// @brief Aggregate live runtime state for one profile binding.
        struct RuntimeState
        {
            Status status = Status::ControlUnavailable; ///< Current descriptor and context resolution.
            bool active = false;                        ///< True while the binding's gesture contributes to its action.
            bool rawActive = false;                     ///< True while its control selectors satisfy the binding before gesture timing.
            std::size_t matchedDeviceCount = 0;         ///< Distinct devices with at least one resolved selector match.
            std::size_t activeDeviceCount = 0;          ///< Devices supplying active controls while the binding is active.
            std::size_t shadowedDeviceCount = 0;        ///< Devices with held chord controls while a more-specific chord shadows it.
        };

        /// @brief Deadzone geometry applied to numeric input values.
        enum class DeadzoneMode : std::uint8_t
        {
            None,
            Axial,
            Radial
        };

        /// @brief Comparison used by an axis-threshold binding.
        enum class AxisCondition : std::uint8_t
        {
            Above,
            Below,
            WithinRange,
            OutsideRange
        };

        // ------------------------------------------------------------
        // Persistent selectors
        // ------------------------------------------------------------

        /// @brief Criteria for matching one or more logical Input devices.
        struct DeviceSelector
        {
            // Device match
            std::optional<std::string> persistentKey{};                                   ///< Persistent device identity; unset matches any value.
            std::optional<Input::Types::DeviceOrigin> origin{};                           ///< Required source origin when set.
            std::optional<std::uint16_t> vendorId{};                                      ///< Required vendor ID when set.
            std::optional<std::uint16_t> productId{};                                     ///< Required product ID when set.
            Input::Types::DeviceCategory categories = Input::Types::DeviceCategory::None; ///< Required capabilities; None matches any.

            // Ambiguity policy
            bool singleDevice = false; ///< Require exactly one matching device.

            /// @brief Checks whether selector fields contain valid values.
            [[nodiscard]] bool isValid() const noexcept
            {
                constexpr std::uint8_t knownCategories = (1U << 7U) - 1U;
                const auto categoryBits = static_cast<std::uint8_t>(categories);
                return (!persistentKey.has_value() || (!persistentKey->empty() && !persistentKey->contains('\0'))) &&
                       (!origin.has_value() || *origin <= Input::Types::DeviceOrigin::OperatingSystemService) &&
                       (categoryBits & static_cast<std::uint8_t>(~knownCategories)) == 0;
            }
            friend bool operator==(const DeviceSelector &, const DeviceSelector &) = default;
        };

        /// @brief Criteria for matching one or more elements on each device.
        struct ElementSelector
        {
            // Control identity
            std::optional<std::string> persistentKey{};         ///< Persistent element identity when supplied by Input.
            std::optional<Input::Types::StandardId> standard{}; ///< Semantic or device-local Generic identity; Generic requires device scope.
            std::optional<Input::Types::HidControlId> hid{};    ///< HID usage identity when available.

            // Reported value filters
            std::optional<Input::Types::ControlKind> controlKind{}; ///< Required physical control class when set.
            std::optional<Input::Types::ValueKind> valueKind{};     ///< Required value representation when set.
            std::optional<Input::Types::ReportingMode> reporting{}; ///< Required reporting mode when set.

            // Ambiguity policy
            bool singleControl = false; ///< Require exactly one matching element per matched device.

            /// @brief Checks that the selector has at least one valid criterion.
            [[nodiscard]] bool isValid() const noexcept
            {
                const bool hasCriterion = persistentKey.has_value() || standard.has_value() || hid.has_value() || controlKind.has_value() ||
                                          valueKind.has_value() || reporting.has_value();
                return hasCriterion && (!persistentKey.has_value() || (!persistentKey->empty() && !persistentKey->contains('\0'))) &&
                       (!standard.has_value() || standard->isValid()) && (!hid.has_value() || hid->isValid()) &&
                       (!controlKind.has_value() || Input::Types::validControlKind(*controlKind)) &&
                       (!valueKind.has_value() || *valueKind <= Input::Types::ValueKind::Spatial) &&
                       (!reporting.has_value() || *reporting <= Input::Types::ReportingMode::Relative);
            }
            friend bool operator==(const ElementSelector &, const ElementSelector &) = default;
        };

        /// @brief Device and element criteria that must both match.
        struct ControlSelector
        {
            ControlSelector() = default;

            /// @brief Selects a standard control on any matching device.
            ControlSelector(Input::Types::StandardId standard) noexcept
                : element{.standard = standard}
            {
            }

            /// @brief Combines explicit device and element criteria.
            [[nodiscard]] static ControlSelector matching(DeviceSelector device, ElementSelector element)
            {
                ControlSelector selector;
                selector.device = std::move(device);
                selector.element = std::move(element);
                return selector;
            }

            // Both selectors' criteria must match.
            DeviceSelector device{};   ///< Device-level criteria.
            ElementSelector element{}; ///< Element-level criteria.

            /// @brief Checks both nested selectors.
            [[nodiscard]] bool isValid() const noexcept
            {
                return device.isValid() && element.isValid();
            }
            friend bool operator==(const ControlSelector &, const ControlSelector &) = default;
        };

        /// @brief Resolved runtime reference to an Input control.
        struct ControlRef
        {
            Input::Types::DeviceId device{};          ///< Logical device identity.
            Input::Types::ElementId element{};        ///< Runtime element identity, when available.
            Input::Types::ControlIdentity identity{}; ///< Portable control identity, when available.

            /// @brief Checks for a valid device and control identity.
            [[nodiscard]] constexpr bool isValid() const noexcept
            {
                return device.isValid() && (element.isValid() || identity.isValid());
            }

            friend constexpr bool operator==(ControlRef, ControlRef) noexcept = default;
        };

        // ------------------------------------------------------------
        // Binding triggers and value processing
        // ------------------------------------------------------------

        /// @brief Fires when all controls in a chord become active.
        struct Press
        {
            friend constexpr bool operator==(Press, Press) noexcept = default;
        };

        /// @brief Fires when an active chord is released.
        struct Release
        {
            friend constexpr bool operator==(Release, Release) noexcept = default;
        };

        /// @brief Fires once after a chord remains active for a duration.
        struct Hold
        {
            Seconds duration{0.5F}; ///< Required uninterrupted active time.
            friend constexpr bool operator==(Hold, Hold) noexcept = default;
        };

        /// @brief Fires after the configured number of short presses.
        struct Tap
        {
            std::uint8_t count = 1;         ///< Number of presses required.
            Seconds maximumDuration{0.25F}; ///< Longest accepted duration for each press.
            Seconds maximumGap{0.3F};       ///< Longest accepted gap between presses.

            friend constexpr bool operator==(Tap, Tap) noexcept = default;
        };

        /// @brief Fires immediately, then repeatedly while a chord remains active.
        struct Repeat
        {
            Seconds initialDelay{0.4F}; ///< Delay before the first repeat.
            Seconds interval{0.05F};    ///< Time between subsequent repeats.

            friend constexpr bool operator==(Repeat, Repeat) noexcept = default;
        };

        /// @brief Gesture assigned to a chord or threshold binding.
        using Gesture = std::variant<Press, Release, Hold, Tap, Repeat>;

        /// @brief Numeric component range and hysteresis for a threshold binding.
        /// @details Bounds compare against the value after ValueSettings; defaults preserve the input's reported units.
        struct AxisThreshold
        {
            // Source and activation range
            std::uint8_t component = 0;                     ///< Numeric component read from the control.
            AxisCondition condition = AxisCondition::Above; ///< Condition evaluated while inactive.
            float activationLow = -0.5F;                    ///< Lower activation bound.
            float activationHigh = 0.5F;                    ///< Upper activation bound.

            // Release range provides hysteresis
            float releaseLow = -0.4F; ///< Lower release bound.
            float releaseHigh = 0.4F; ///< Upper release bound.

            friend constexpr bool operator==(AxisThreshold, AxisThreshold) noexcept = default;
        };

        /// @brief Per-binding numeric shaping applied before contribution.
        struct ValueSettings
        {
            // Deadzone shape and bounds
            DeadzoneMode deadzone = DeadzoneMode::None; ///< Deadzone geometry.
            float innerDeadzone = 0.0F;                 ///< Magnitude at which output begins.
            float outerDeadzone = 1.0F;                 ///< Magnitude mapped to full output.

            // Response curve and output scale
            float curveExponent = 1.0F; ///< Exponent applied to normalized magnitude.
            float scale = 1.0F;         ///< Contribution multiplier.
            bool invert = false;        ///< Reverses the resulting component sign.

            friend constexpr bool operator==(ValueSettings, ValueSettings) noexcept = default;
        };

        /// @brief Binding that recognizes a chord across all matching logical Input devices and contributes a scaled value.
        /// @details Each selector may match on any eligible device. A chord whose controls match on one device works the same way.
        struct Chord
        {
            // Controls and gesture
            std::vector<ControlSelector> controls{};                   ///< Required controls; their order is used by ListedOrder.
            Gesture gesture = Press{};                                 ///< Gesture evaluated while the chord is active.
            ChordOrderPolicy orderPolicy = ChordOrderPolicy::AnyOrder; ///< Whether controls must activate in their listed order.

            // Action contribution
            ActionComponent target = ActionComponent::Scalar; ///< Action component receiving the contribution.
            float scale = 1.0F;                               ///< Boolean contribution magnitude and sign.
            ValueSettings settings{};                         ///< Per-binding shaping for numeric contributions.

            friend bool operator==(const Chord &, const Chord &) = default;
        };

        /// @brief Binding that turns a numeric threshold into a gesture.
        struct Threshold
        {
            // Control, threshold, and gesture
            ControlSelector control{}; ///< Numeric control to monitor.
            AxisThreshold threshold{}; ///< Activation and release conditions.
            Gesture gesture = Press{}; ///< Gesture evaluated from threshold state.

            // Action contribution
            ActionComponent target = ActionComponent::Scalar; ///< Action component receiving the contribution.
            float scale = 1.0F;                               ///< Boolean contribution magnitude and sign.
            ValueSettings settings{};                         ///< Shaping applied before threshold comparison and contribution.

            friend bool operator==(const Threshold &, const Threshold &) = default;
        };

        /// @brief Binding that maps a continuous Input value into an action.
        struct Value
        {
            // Input component and action target
            ControlSelector control{};                        ///< Numeric control to map.
            std::uint8_t sourceComponent = 0;                 ///< Component read from the source value.
            ActionComponent target = ActionComponent::Scalar; ///< Action component receiving the value.

            // Per-binding value shaping
            ValueSettings settings{}; ///< Deadzone, response curve, scale, and inversion.

            friend bool operator==(const Value &, const Value &) = default;
        };

        /// @brief Binding that forwards committed text from Input.
        struct Text
        {
            friend constexpr bool operator==(Text, Text) noexcept = default;
        };

        /// @brief Input source and behavior stored by a binding.
        using Source = std::variant<Chord, Threshold, Value, Text>;

        /// @brief Serializable definition of one profile binding.
        struct Definition
        {
            // Action receiving this binding
            std::string actionKey{}; ///< Stable key of the target action.

            // Input source and its trigger or mapping
            Source source{}; ///< Binding source, gesture, and contribution settings.

            friend bool operator==(const Definition &, const Definition &) = default;
        };

        /// @brief Editable profile entry with its current ID and enabled state.
        struct Info
        {
            Id id{};                 ///< Profile-local identity.
            Definition definition{}; ///< Stored binding data.
            bool enabled = true;     ///< Whether the processor evaluates this binding.

            friend bool operator==(const Info &, const Info &) = default;
        };

        /// @brief Event emitted when a binding's gesture triggers.
        struct TriggerEvent
        {
            ActionId action{};                        ///< Triggered action.
            Id binding{};                             ///< Binding that produced the trigger.
            TriggerKind trigger = TriggerKind::Press; ///< Trigger category.
            ControlRef control{};                     ///< Control responsible for the event, when available.
            std::uint64_t inputSequence = 0;          ///< Source Input event sequence.
            bool active = false;                      ///< Whether the binding remains active after the event.
        };

        /// @brief Input class accepted by one binding capture.
        enum class CaptureMode : std::uint8_t
        {
            Automatic,
            Chord,
            Numeric
        };

        /// @brief Edit policy for one action's bindings in a Profile.
        enum class EditMode : std::uint8_t
        {
            Replace,
            Add
        };

        /// @brief Result of adding a binding to a Processor profile.
        struct EditResult
        {
            Id id{};                             ///< Identity assigned to the new binding.
            EditMode mode = EditMode::Replace;   ///< Whether prior bindings were replaced or retained.
            std::size_t removedBindingCount = 0; ///< Existing bindings removed for this action.
        };

        /// @brief Filters and timing limits for interactive binding capture.
        struct CaptureOptions
        {
            // Input class selection
            CaptureMode mode = CaptureMode::Automatic; ///< Infer the source from input, or capture only a chord or numeric control.

            // Device scope and capture filters
            DeviceSelector device{}; ///< Filters capture and scopes its selectors when set; empty targets any device for semantic standards.
            std::optional<Input::Types::ControlKind> controlKind{};                                        ///< Required control kind when set.
            Input::Types::ControlCategory excludedControlCategories = Input::Types::ControlCategory::None; ///< Control categories ignored by capture.
            std::optional<Input::Types::ReportingMode> reporting{}; ///< Required absolute or relative reporting mode when set.
            std::optional<std::size_t> componentCount{}; ///< Required numeric component count; inferred from ValueKind when metadata is absent.

            // Capture timing and limits
            Seconds timeout{5.0F};                 ///< Maximum duration before an unfinished capture times out.
            Seconds axisSelectionWindow{0.2F};     ///< Time to compare numeric candidates after the first meaningful movement.
            std::size_t maximumChordControls = 8;  ///< Maximum controls retained in one chord.
            float axisActivationThreshold = 0.25F; ///< Normalized movement required to begin absolute-axis capture.

            /// @brief Checks whether filters and timing limits are valid.
            [[nodiscard]] bool isValid() const noexcept
            {
                return mode <= CaptureMode::Numeric && device.isValid() &&
                       (!controlKind.has_value() || Input::Types::validControlKind(*controlKind)) &&
                       Input::Types::validControlCategories(excludedControlCategories) && std::isfinite(timeout.count()) &&
                       (!reporting.has_value() || *reporting <= Input::Types::ReportingMode::Relative) && timeout.count() > 0.0F &&
                       (!componentCount.has_value() || *componentCount > 0) && std::isfinite(axisSelectionWindow.count()) &&
                       axisSelectionWindow.count() > 0.0F && axisSelectionWindow <= timeout && maximumChordControls > 0 &&
                       maximumChordControls <= 32 && std::isfinite(axisActivationThreshold) && axisActivationThreshold > 0.0F &&
                       axisActivationThreshold <= 1.0F;
            }
        };

        /// @brief Current phase of a binding capture operation.
        enum class CaptureState : std::uint8_t
        {
            Waiting,
            Collecting,
            Resynchronizing,
            Captured,
            LimitReached,
            Interrupted,
            Cancelled,
            TimedOut
        };

        /// @brief Captured discrete controls in press order; the resulting chord is evaluated across matching devices.
        struct CapturedChord
        {
            std::vector<ControlSelector> controls{}; ///< One or more controls; the order affects behavior only when opted into.
        };

        /// @brief Captured numeric element component selected by axis movement.
        struct CapturedValue
        {
            ControlSelector control{};                                                     ///< Element that reported the selected numeric value.
            std::uint8_t component = 0;                                                    ///< Component with the greatest observed movement.
            Input::Types::ReportingMode reporting = Input::Types::ReportingMode::Absolute; ///< Source reporting mode.
        };

        /// @brief Captured source and its initial selector resolution status.
        struct Captured
        {
            // Captured source and initial resolution status
            std::variant<CapturedChord, CapturedValue> source{}; ///< Discrete chord or numeric component.
            Status status = Status::Ready;                       ///< Resolution against descriptors at capture time.
        };
    } // namespace Binding

    // ------------------------------------------------------------
    // Action values and callback events
    // ------------------------------------------------------------

    /// @brief Two-component floating-point action value.
    using Vector2 = Input::Types::Vector2F32;

    /// @brief Value produced by an action's aggregate state.
    using ActionValue = InputValue;

    /// @brief Current aggregate state and transition flags for one action.
    struct ActionState
    {
        // Aggregate activation state
        bool active = false;      ///< True while at least one active binding contributes.
        bool activated = false;   ///< True on the update this action became active.
        bool deactivated = false; ///< True on the update this action became inactive.

        // Current combined value
        ActionValue value{}; ///< Current combined output value.
    };

    /// @brief Event describing an action's aggregate activation state.
    struct StateEvent
    {
        ActionId action{};   ///< Action whose state changed or remains active.
        ActionState state{}; ///< Current aggregate state.
    };

    /// @brief Event describing a source-control or aggregate-value change.
    struct ValueChangeEvent
    {
        // Action and binding that changed
        ActionId action{};     ///< Action receiving the changed value.
        Binding::Id binding{}; ///< Binding that produced the change.

        // Input value that produced the change
        Binding::ControlRef control{};                                                 ///< Source control.
        Input::Types::ReportingMode reporting = Input::Types::ReportingMode::Absolute; ///< Source reporting mode.
        InputValue inputValue{};                                                       ///< Current source value.
        InputValue previousInputValue{};                                               ///< Previous source value when known.
        bool inputPreviousKnown = false;                                               ///< Whether previousInputValue has a known baseline.

        // Combined action value
        ActionValue previousValue{}; ///< Aggregate action value before this change.
        ActionValue value{};         ///< Aggregate action value after this change.
    };

    /// @brief Callback for binding trigger events.
    using TriggerCallback = void (*)(void *, const Binding::TriggerEvent &);

    /// @brief Callback for aggregate activation-state events.
    using StateCallback = void (*)(void *, const StateEvent &);

    /// @brief Callback for input or aggregate value changes.
    using ValueChangeCallback = void (*)(void *, const ValueChangeEvent &);

    /// @brief Callback for committed text events.
    using TextCallback = void (*)(void *, ActionId, Binding::Id, Input::Types::SurfaceId, const Input::Types::TextEvent &);

    /// @brief Synchronous callbacks invoked by Processor for one action.
    struct ActionCallbacks
    {
        // Callback context
        void *userData = nullptr; ///< User pointer passed to each callback.

        // Trigger and held-state notifications
        TriggerCallback onTriggered = nullptr; ///< Called for each binding trigger.
        StateCallback onActivated = nullptr;   ///< Called when aggregate state becomes active.
        StateCallback whileActive = nullptr;   ///< Called once per update while aggregate state is active.
        StateCallback onDeactivated = nullptr; ///< Called when aggregate state becomes inactive.

        // Continuous value and text notifications
        ValueChangeCallback onValueChanged = nullptr; ///< Called when an input or aggregate value changes.
        TextCallback onText = nullptr;                ///< Called for each accepted committed text event.
    };

} // namespace GameWIP::Action::Types

namespace GameWIP::Action
{
    /// @brief Programmer-defined context and activation policy.
    struct ContextDefinition
    {
        // Stable key and display label
        std::string key{};   ///< Stable key referenced by ActionDefinition::contexts.
        std::string label{}; ///< Optional user-facing name.

        // Priority and activation behavior
        int priority = 0;                                      ///< Higher priority contexts take precedence.
        Types::ContextMode mode = Types::ContextMode::Overlay; ///< Overlay or exclusive activation behavior.
        bool activeByDefault = false;                          ///< Whether a new Processor starts this context active.
        bool bindingCapture = false;                           ///< Marks the exclusive context activated by BindingSession.
    };

    /// @brief Programmer-defined action behavior and user binding limits.
    struct ActionDefinition
    {
        // Stable key and display grouping
        std::string key{};   ///< Stable key referenced by bindings and saved profiles.
        std::string label{}; ///< Optional user-facing action name.
        std::string group{}; ///< Optional UI grouping label.

        // Runtime behavior and binding choices
        Types::ActionKind kind = Types::ActionKind::Button;         ///< Output value shape.
        Types::ActionSettings settings{};                           ///< Aggregate value behavior.
        Types::ActionCallbacks callbacks{};                         ///< Synchronous action notifications.
        std::vector<std::string> contexts{};                        ///< Contexts where the action and all its bindings are active.
        std::vector<Types::Binding::TriggerKind> allowedTriggers{}; ///< Accepted trigger kinds; empty accepts any kind.
    };

    /// @brief Complete programmer-defined action map and initial profile bindings.
    struct MapDefinition
    {
        // Programmable map structure
        std::vector<ContextDefinition> contexts{}; ///< Contexts available to the map.
        std::vector<ActionDefinition> actions{};   ///< Actions and their callback behavior.

        // Initial profile bindings and global chord behavior
        std::vector<Types::Binding::Definition> bindings{}; ///< Authored bindings copied into each new default Profile.
        Types::Binding::ChordResolution chordResolution = Types::Binding::ChordResolution::MostSpecific; ///< Global chord policy.
    };

    /// @brief One profile binding without its runtime-only profile identity.
    struct SavedBinding
    {
        Types::Binding::Definition definition{}; ///< Portable authored binding definition.
        bool enabled = true;                     ///< Whether the binding is enabled.

        friend bool operator==(const SavedBinding &, const SavedBinding &) = default;
    };

    /// @brief Value representation of editable profile data for application persistence.
    struct ProfileData
    {
        std::vector<SavedBinding> bindings{}; ///< Ordered bindings; runtime binding IDs are assigned when a Profile is made.

        friend bool operator==(const ProfileData &, const ProfileData &) = default;
    };
} // namespace GameWIP::Action
