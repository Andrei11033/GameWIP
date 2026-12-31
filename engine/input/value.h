/// @file value.h
/// @brief Typed access to numeric Input value components.
#pragma once

#include "input/types.h"

#if defined(__has_include)
#if __has_include("input/input_export.h")
#include "input/input_export.h"
#endif
#endif
#ifndef INPUT_EXPORT
#define INPUT_EXPORT
#endif

#include <cstddef>
#include <optional>

namespace GameWIP::Input::Values
{
    /// @brief Extracts one numeric component without changing its scalar type.
    /// @details Spatial values expose position components first, followed by orientation.
    /// Components from invalid spatial parts, Boolean values, and unsupported indices are absent.
    /// @param value Value to inspect.
    /// @param index Zero-based component index.
    /// @return The original typed component, or no value when it is unavailable.
    [[nodiscard]] INPUT_EXPORT std::optional<Types::Scalar> component(const Types::Value &value, std::size_t index) noexcept;
} // namespace GameWIP::Input::Values
