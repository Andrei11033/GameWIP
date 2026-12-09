/// @file backend_writer_helpers.h
/// @brief Shared private helpers for Input backend state updates.
#pragma once

#include "input/types.h"

#include <cstddef>
#include <span>
#include <string_view>

namespace GameWIP::Input::Internal
{
    struct SystemState;
}

namespace GameWIP::Input::Internal::Helpers
{
    [[nodiscard]] bool hasActiveSource(const Types::DeviceInfo &device) noexcept;
    [[nodiscard]] Types::DeviceCategory sourceCategories(std::span<const Types::SourceInfo> sources) noexcept;
    [[nodiscard]] std::string_view preferredDeviceName(
        const SystemState &state,
        std::span<const Types::SourceInfo> sources,
        std::string_view fallback) noexcept;
    [[nodiscard]] Types::BackendKind controlNameBackend(const Types::ElementInfo &element) noexcept;
    [[nodiscard]] bool controlNameBackendWins(const SystemState &state, Types::BackendKind candidate, Types::BackendKind current) noexcept;
    [[nodiscard]] std::size_t findMergeTarget(const SystemState &state, const Types::DeviceInfo &device) noexcept;
    [[nodiscard]] bool hasSource(const Types::DeviceInfo &device, const Types::SourceInfo &source) noexcept;
    [[nodiscard]] bool hasElementKey(const Types::DeviceInfo &device, const Types::ElementInfo &element) noexcept;
    [[nodiscard]] bool sameComponents(std::span<const Types::ComponentInfo> left, std::span<const Types::ComponentInfo> right) noexcept;
    [[nodiscard]] bool elementKeyBelongsToSource(const Types::ElementInfo &element, const Types::SourceInfo &source) noexcept;
    [[nodiscard]] bool belongsToSource(
        const SystemState &state,
        const Types::DeviceInfo &device,
        const Types::ElementInfo &element,
        std::size_t sourceIndex) noexcept;
    [[nodiscard]] bool hasActiveElementSource(
        const SystemState &state,
        const Types::DeviceInfo &device,
        const Types::ElementInfo &element,
        std::size_t excludedSource) noexcept;
} // namespace GameWIP::Input::Internal::Helpers
