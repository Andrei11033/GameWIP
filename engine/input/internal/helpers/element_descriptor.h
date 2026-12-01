/// @file element_descriptor.h
/// @brief Shared validation for portable Input element descriptors.
#pragma once

#include "input/types.h"

#include <span>
#include <string_view>

namespace GameWIP::Input::Internal::Helpers
{
    /// @brief Checks whether portable element metadata is internally consistent.
    [[nodiscard]] bool validElementDescriptor(
        std::string_view name,
        const Types::ControlIdentity &identity,
        Types::ValueKind kind,
        Types::ReportingMode reporting,
        std::span<const Types::ComponentInfo> components) noexcept;
} // namespace GameWIP::Input::Internal::Helpers
