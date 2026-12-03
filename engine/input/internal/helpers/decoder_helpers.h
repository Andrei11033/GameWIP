/// @file decoder_helpers.h
/// @brief Shared private helpers for Input decoders.
#pragma once

#include "input/types.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace GameWIP::Input::Internal::Helpers
{
    /// @brief Builds the session key used to track one backend source.
    [[nodiscard]] std::string sourceKey(const Types::DeviceInfo &device, const Types::SourceInfo &source, std::size_t sourceIndex);

    /// @brief Builds a source-scoped persistent key for a decoded control.
    [[nodiscard]] std::string sourceElementKey(std::string_view sourceKey, std::string_view elementKey);

    /// @brief Builds a persistent key shared by decoder contributions across sources.
    [[nodiscard]] std::string sharedDecoderElementKey(std::string_view elementKey);
} // namespace GameWIP::Input::Internal::Helpers
