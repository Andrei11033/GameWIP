/// @file action_helpers.h
/// @brief Shared Action validation and Input descriptor helpers.

#pragma once

#include "action/internal/action_state.h"

#include <optional>
#include <span>

namespace GameWIP::Action::Internal::Helpers
{
    inline constexpr std::size_t kMaximumChordControls = 32;

    // Map and profile lookup
    [[nodiscard]] std::optional<std::size_t> actionIndex(const MapState &map, std::string_view key) noexcept;
    [[nodiscard]] std::optional<std::size_t> contextIndex(const MapState &map, std::string_view key) noexcept;
    [[nodiscard]] std::optional<std::size_t> bindingIndex(const ProfileState &profile, Types::Binding::Id id) noexcept;

    // Action context membership
    [[nodiscard]] bool actionContextEffective(const ProcessorState &state, std::size_t action) noexcept;
    [[nodiscard]] bool actionsShareEffectiveContext(const ProcessorState &state, std::size_t first, std::size_t second) noexcept;

    // Map and binding validation
    [[nodiscard]] GameWIP::Status::Types::Status validateMap(const MapDefinition &definition) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status validateBinding(const MapDefinition &definition, const Types::Binding::Definition &binding) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status validateBinding(const MapState &map, const Types::Binding::Definition &binding) noexcept;
    [[nodiscard]] bool triggerAllowed(const ActionDefinition &action, Types::Binding::TriggerKind trigger) noexcept;
    [[nodiscard]] Types::Binding::TriggerKind triggerKind(const Types::Binding::Gesture &gesture) noexcept;
    [[nodiscard]] bool isStrictChordSubset(const Types::Binding::Chord &subset, const Types::Binding::Chord &superset) noexcept;

    // Input descriptor matching
    [[nodiscard]] Input::Types::DeviceSelector inputSelector(const Types::Binding::DeviceSelector &selector) noexcept;
    [[nodiscard]] Input::Types::ElementSelector inputSelector(const Types::Binding::ElementSelector &selector) noexcept;
    [[nodiscard]] bool matches(
        const Input::Types::DeviceInfo &device,
        const Input::Types::ElementInfo &element,
        const Types::Binding::ControlSelector &selector) noexcept;
    [[nodiscard]] bool sameIdentity(Input::Types::ControlIdentity left, Input::Types::ControlIdentity right) noexcept;
    [[nodiscard]] const Input::Types::ElementInfo *findEventElement(
        const Input::Types::Event &event,
        std::span<const Input::Types::DeviceInfo> devices,
        Input::Types::DeviceId &device) noexcept;

    // Input value and binding source access
    [[nodiscard]] std::optional<double> numericComponent(const Input::Types::Value &value, std::uint8_t index) noexcept;
    [[nodiscard]] const Types::Binding::ControlSelector *selectorAt(const Types::Binding::Source &source, std::size_t index) noexcept;
    [[nodiscard]] std::size_t selectorCount(const Types::Binding::Source &source) noexcept;
    [[nodiscard]] Types::Binding::Gesture gesture(const Types::Binding::Source &source) noexcept;
} // namespace GameWIP::Action::Internal::Helpers
