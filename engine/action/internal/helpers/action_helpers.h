/// @file action_helpers.h
/// @brief Shared Action validation and Input descriptor helpers.

#pragma once

#include "action/internal/action_state.h"

#include <optional>
#include <span>

namespace GameWIP::Action::Internal::Helpers
{
    // Map and profile lookup
    [[nodiscard]] std::optional<std::size_t> actionIndex(const MapState &map, std::string_view key) noexcept;
    [[nodiscard]] std::optional<std::size_t> contextIndex(const MapState &map, std::string_view key) noexcept;
    [[nodiscard]] std::optional<std::size_t> bindingIndex(const ProfileState &profile, Types::BindingId id) noexcept;

    // Map and binding validation
    [[nodiscard]] GameWIP::Status::Types::Status validateMap(const MapDefinition &definition) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status validateBinding(const MapDefinition &definition, const Types::BindingDefinition &binding) noexcept;
    [[nodiscard]] GameWIP::Status::Types::Status validateBinding(const MapState &map, const Types::BindingDefinition &binding) noexcept;
    [[nodiscard]] bool triggerAllowed(const ActionDefinition &action, Types::TriggerKind trigger) noexcept;
    [[nodiscard]] Types::TriggerKind triggerKind(const Types::Gesture &gesture) noexcept;
    [[nodiscard]] bool isStrictChordSubset(const Types::ChordBinding &subset, const Types::ChordBinding &superset) noexcept;

    // Input descriptor matching
    [[nodiscard]] Input::Types::DeviceSelector inputSelector(const Types::DeviceSelector &selector) noexcept;
    [[nodiscard]] Input::Types::ElementSelector inputSelector(const Types::ElementSelector &selector) noexcept;
    [[nodiscard]] bool matches(
        const Input::Types::DeviceInfo &device,
        const Input::Types::ElementInfo &element,
        const Types::ControlSelector &selector) noexcept;
    [[nodiscard]] bool sameIdentity(Input::Types::ControlIdentity left, Input::Types::ControlIdentity right) noexcept;
    [[nodiscard]] const Input::Types::ElementInfo *findEventElement(
        const Input::Types::Event &event,
        std::span<const Input::Types::DeviceInfo> devices,
        Input::Types::DeviceId &device) noexcept;

    // Input value and binding source access
    [[nodiscard]] std::optional<double> numericComponent(const Input::Types::Value &value, std::uint8_t index) noexcept;
    [[nodiscard]] const Types::ControlSelector *selectorAt(const Types::BindingSource &source, std::size_t index) noexcept;
    [[nodiscard]] std::size_t selectorCount(const Types::BindingSource &source) noexcept;
    [[nodiscard]] Types::Gesture gesture(const Types::BindingSource &source) noexcept;
} // namespace GameWIP::Action::Internal::Helpers
