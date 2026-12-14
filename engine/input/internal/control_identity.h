/// @file control_identity.h
/// @brief Canonical identity helpers for logical Input control aggregation.
#pragma once

#include "input/types.h"

#include <cstdint>
#include <optional>
#include <tuple>

namespace GameWIP::Input::Internal
{
    using ControlIdentityKey =
        std::tuple<std::uint8_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>;

    /// @brief Returns a normalized identity for aggregation and queries.
    /// @details A valid StandardId is primary; generic IDs also retain valid HID detail when available.
    [[nodiscard]] inline std::optional<Types::ControlIdentity> canonicalControlIdentity(Types::ControlIdentity identity) noexcept
    {
        if(identity.standard.has_value() && identity.standard->isValid())
        {
            Types::ControlIdentity canonical{.standard = identity.standard};
            if(Types::isGenericStandardId(*identity.standard) && identity.hid.has_value() && identity.hid->isValid())
            {
                canonical.hid = identity.hid;
            }
            return canonical;
        }
        if(identity.hid.has_value() && identity.hid->isValid())
        {
            return Types::ControlIdentity{.hid = identity.hid};
        }
        return std::nullopt;
    }

    /// @brief Returns the canonical shared identity used to aggregate a Boolean element.
    /// @details A valid StandardId is primary; HID identity is the fallback. Generic IDs retain HID detail when available.
    [[nodiscard]] inline std::optional<Types::ControlIdentity> aggregateControlIdentity(const Types::ElementInfo &element) noexcept
    {
        return canonicalControlIdentity(element.identity);
    }

    /// @brief Builds an allocation-free ordering key for a canonical control identity.
    [[nodiscard]] inline ControlIdentityKey controlIdentityKey(const Types::ControlIdentity &identity) noexcept
    {
        if(identity.standard.has_value() && identity.standard->isValid())
        {
            return {0, static_cast<std::uint32_t>(identity.standard->domain), identity.standard->code, 0, 0, 0, 0, 0};
        }
        if(identity.hid.has_value() && identity.hid->isValid())
        {
            return {
                1,
                0,
                0,
                identity.hid->usagePage,
                identity.hid->usage,
                identity.hid->collection,
                identity.hid->reportId,
                identity.hid->component,
            };
        }
        return {2, 0, 0, 0, 0, 0, 0, 0};
    }

    /// @brief Builds the sort key shared by the core aggregator and captured-frame queries.
    [[nodiscard]] inline auto logicalControlKey(Types::DeviceId device, const Types::ControlIdentity &identity) noexcept
    {
        return std::tuple{device.instance, device.slot, device.generation, controlIdentityKey(identity)};
    }

    /// @brief Builds the logical value-group ordering key, including reporting mode.
    /// @details Backend storage kinds may differ; the selected source's metadata determines the public value shape.
    [[nodiscard]] inline auto logicalValueKey(Types::DeviceId device, const Types::ControlIdentity &identity, Types::ReportingMode reporting) noexcept
    {
        return std::tuple{device.instance, device.slot, device.generation, controlIdentityKey(identity), static_cast<std::uint8_t>(reporting)};
    }
} // namespace GameWIP::Input::Internal
