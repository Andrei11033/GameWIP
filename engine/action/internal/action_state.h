/// @file action_state.h
/// @brief Private storage shared by Action implementation files.

#pragma once

#include "action/action.h"

#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace GameWIP::Action::Internal
{
    struct MapState
    {
        MapDefinition definition{};
        std::vector<std::vector<Types::ContextId>> actionContexts{};
    };

    struct ProfileState
    {
        std::shared_ptr<const MapState> map{};
        std::vector<Types::Binding::Info> bindings{};
        std::uint32_t nextBindingId = 1;
    };

    struct ResolvedControl
    {
        // Selector match and Input identity
        std::uint32_t selectorIndex = 0;
        Types::Binding::ControlRef ref{};
        Input::Types::ControlIdentity identity{};

        // Latest reported input value
        Input::Types::ValueKind valueKind = Input::Types::ValueKind::None;
        Input::Types::ReportingMode reporting = Input::Types::ReportingMode::Absolute;
        Input::Types::Value value{};
        bool valueKnown = false;

        // Gesture and threshold state
        bool active = false;
        bool armed = true;
        bool thresholdActive = false;
        std::uint64_t lastSequence = 0;
    };

    struct BindingGestureRuntime
    {
        // Common gesture state for device-local bindings and binding-wide chords
        bool active = false;
        bool rawActive = false;
        bool holdTriggered = false;
        bool repeatDelayDone = false;

        // Gesture timing and tap count
        float pressSeconds = 0.0F;
        float gestureSeconds = 0.0F;
        float repeatSeconds = 0.0F;
        float tapGapSeconds = 0.0F;
        std::uint8_t tapCount = 0;

        // Last trigger source and event order
        Types::Binding::ControlRef triggerControl{};
        std::uint64_t lastSequence = 0;
    };

    struct BindingDeviceRuntime : BindingGestureRuntime
    {
        Input::Types::DeviceId device{};
    };

    struct BindingChordRuntime : BindingGestureRuntime
    {
        bool shadowed = false;
        bool candidateActive = false;           ///< Selectors are active before chord shadowing is applied.
        std::uint32_t triggerSelectorIndex = 0; ///< Selector group for the gesture's most recent trigger control.
    };

    struct BindingRuntime
    {
        // Resolved binding state
        Types::Binding::Id id{};
        Types::Binding::Status status = Types::Binding::Status::ControlUnavailable;
        bool resolved = false;

        // Resolved controls and compact device membership for chords
        std::vector<ResolvedControl> controls{};
        std::vector<Input::Types::DeviceId> chordMatchedDevices{};

        // Per-device state for threshold/value bindings and one global chord state
        std::vector<BindingDeviceRuntime> devices{};
        BindingChordRuntime chord{};
        std::vector<std::uint64_t> chordSelectorSequences{};
    };

    struct EventControlRoute
    {
        std::size_t bindingIndex = 0;
        std::size_t controlIndex = 0;
    };

    struct DeviceRouteHash
    {
        [[nodiscard]] std::size_t operator()(Input::Types::DeviceId id) const noexcept
        {
            std::size_t hash = static_cast<std::size_t>(id.instance ^ (id.instance >> 32U));
            hash ^= static_cast<std::size_t>(id.slot) + std::size_t{0x9E3779B9U} + (hash << 6U) + (hash >> 2U);
            hash ^= static_cast<std::size_t>(id.generation) + std::size_t{0x9E3779B9U} + (hash << 6U) + (hash >> 2U);
            return hash;
        }
    };

    struct ElementRouteHash
    {
        [[nodiscard]] std::size_t operator()(Input::Types::ElementId id) const noexcept
        {
            std::size_t hash = DeviceRouteHash{}(id.device);
            hash ^= static_cast<std::size_t>(id.slot) + std::size_t{0x9E3779B9U} + (hash << 6U) + (hash >> 2U);
            hash ^= static_cast<std::size_t>(id.generation) + std::size_t{0x9E3779B9U} + (hash << 6U) + (hash >> 2U);
            return hash;
        }
    };

    struct ContextRuntime
    {
        bool active = false;
        bool effective = false;
        bool wasEffective = false;
        std::uint64_t activationOrder = 0;
    };

    struct ProcessorState
    {
        // Map and editable profile ownership
        std::shared_ptr<const MapState> map{};
        Profile profile{};
        ProfileState *profileState = nullptr;

        // Runtime action, context, and binding state
        std::vector<Types::ActionState> actions{};
        std::vector<ContextRuntime> contexts{};
        std::vector<BindingRuntime> bindings{};
        std::unordered_map<Input::Types::ElementId, std::vector<EventControlRoute>, ElementRouteHash> routesByElement{};
        std::unordered_map<Input::Types::DeviceId, std::vector<EventControlRoute>, DeviceRouteHash> routesByDevice{};
        bool eventRoutesDirty = true;
        std::uint64_t contextSequence = 0;
        std::uint64_t deviceRevision = 0;
        bool descriptorsResolved = false;

        // Latest successful Input snapshot, used to refresh profile edits immediately.
        std::vector<Input::Types::DeviceInfo> latestDevices{};
        std::vector<Input::Types::ElementState> latestElementStates{};
        std::vector<Input::Types::ControlState> latestControlStates{};
        std::vector<Input::Types::DeviceInfo> pendingLatestDevices{};
        std::vector<Input::Types::ElementState> pendingLatestElementStates{};
        std::vector<Input::Types::ControlState> pendingLatestControlStates{};
        std::uint64_t latestDeviceRevision = 0;
        bool hasLatestInputSnapshot = false;
        std::optional<Types::UpdateScope> latestScope{};

        // Reentrancy guards
        bool updating = false;
        bool changingContexts = false;
    };

    enum class BindingCaptureMode : std::uint8_t
    {
        Undetermined,
        Chord,
        AbsoluteValue,
        RelativeValue
    };

    struct CapturedControlRuntime
    {
        Types::Binding::ControlRef ref{};
        Input::Types::Value releaseValue{};
        bool active = true;
    };

    struct CapturedAxisRuntime
    {
        Types::Binding::ControlRef ref{};
        Types::Binding::ControlSelector selector{};
        Types::Binding::Status status = Types::Binding::Status::Ready;
        Input::Types::ReportingMode reporting = Input::Types::ReportingMode::Absolute;
        std::uint8_t component = 0;
        double center = 0.0;
        double scale = 0.0;
        double movement = 0.0;
        bool calibrated = false;
    };

    struct BindingCaptureState
    {
        // Capture request and result
        Types::Binding::CaptureOptions options{};
        Types::Binding::CaptureState state = Types::Binding::CaptureState::Waiting;
        Types::Binding::Captured result{};

        // Captured inputs and timing
        BindingCaptureMode mode = BindingCaptureMode::Undetermined;
        std::vector<CapturedControlRuntime> controls{};
        std::vector<CapturedAxisRuntime> axes{};
        std::uint64_t lastFrameSequence = 0;
        std::uint64_t lastEventSequence = 0;
        float elapsed = 0.0F;
        float axisSelectionElapsed = 0.0F;
        bool hasResult = false;
    };

    struct BindingSessionState
    {
        // Processor and capture ownership
        Processor *processor = nullptr;
        BindingCapture capture{};
        bool captureContextActive = false;

        // Binding destination and optional automatic recipe
        std::string actionKey{};
        std::optional<Types::Binding::Source> automaticSource{};
        Types::Binding::EditMode automaticEditMode = Types::Binding::EditMode::Replace;
        std::optional<Types::Binding::EditResult> edit{};
    };
} // namespace GameWIP::Action::Internal
