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
    /// @brief Compares source control identities while ignoring decoder-assigned generic StandardIds.
    [[nodiscard]] inline bool sameControlIdentity(Types::ControlIdentity left, Types::ControlIdentity right) noexcept
    {
        const bool leftGeneric = left.standard.has_value() && Types::isGenericStandardId(*left.standard);
        const bool rightGeneric = right.standard.has_value() && Types::isGenericStandardId(*right.standard);
        if(!leftGeneric && !rightGeneric)
        {
            return left == right;
        }

        if(left.hid.has_value() && right.hid.has_value() && left.hid != right.hid)
        {
            return false;
        }
        if(left.standard.has_value() && !leftGeneric && right.standard.has_value() && !rightGeneric && left.standard != right.standard)
        {
            return false;
        }
        return true;
    }

    /// @brief Combines identity metadata while keeping semantic StandardIds ahead of generic ordinals.
    [[nodiscard]] inline Types::ControlIdentity mergeControlIdentity(Types::ControlIdentity current, const Types::ControlIdentity &incoming) noexcept
    {
        const bool currentGeneric = current.standard.has_value() && Types::isGenericStandardId(*current.standard);
        const bool incomingGeneric = incoming.standard.has_value() && Types::isGenericStandardId(*incoming.standard);
        if(incoming.standard.has_value() && !incomingGeneric)
        {
            current.standard = incoming.standard;
        }
        else if(!current.standard.has_value() || (currentGeneric && incomingGeneric))
        {
            current.standard = incoming.standard;
        }
        if(!current.hid.has_value())
        {
            current.hid = incoming.hid;
        }
        return current;
    }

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
