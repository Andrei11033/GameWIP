/// @file backend.h
/// @brief Shared backend registration contract and metadata priorities.
#pragma once

#include "input/types.h"
#include "status/result.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace GameWIP::Input::Internal
{
    struct SystemState;
    class BackendWriter;
} // namespace GameWIP::Input::Internal

namespace GameWIP::Input::Internal::Backends
{
    /// @brief Field-specific precedence for conflicting backend observations.
    /// @details Higher values win; backend registration order breaks ties. Categories and stable identities are combined, not prioritized.
    struct Priorities
    {
        std::int32_t controlValue = 0; ///< Numeric logical value selection.
        std::int32_t deviceName = 0;   ///< Human-readable logical device name selection.
        std::int32_t controlName = 0;  ///< Human-readable element label selection.
    };

    /// @brief Lifecycle callbacks installed for one System-owned input backend.
    struct Hooks
    {
        using CaptureCallback = GameWIP::Status::Types::Status (*)(BackendWriter &, void *) noexcept;
        using StopCallback = GameWIP::Status::Types::Status (*)(void *) noexcept;

        CaptureCallback capture = nullptr;
        StopCallback stop = nullptr;

        // Backend identity and conflict policy
        std::optional<Types::BackendKind> backend{};
        Priorities priorities{};
        std::string_view failureContext{};

        // Callback state
        void *context = nullptr;
    };

    /// @brief Build-selected Input backend module metadata.
    /// @details One module entry is generated for every backend folder. Platform CMake selects its implementation; unsupported modules remain
    /// visible with `platformAvailable == false`.
    struct Module
    {
        using InitializeCallback = GameWIP::Status::Types::Status (*)(SystemState &) noexcept;
        using AttachCallback = GameWIP::Status::Types::Status (*)(SystemState &, void *) noexcept;
        using CaptureAttachmentCallback = GameWIP::Status::Types::Status (*)(SystemState &, BackendWriter &, void *) noexcept;
        using MessageCallback =
            GameWIP::Status::Types::Status (*)(SystemState &, void *, std::uint32_t, std::uint64_t, std::int64_t, bool &) noexcept;
        using DetachCallback = GameWIP::Status::Types::Status (*)(SystemState &, void *) noexcept;

        Types::BackendKind backend = Types::BackendKind::Synthetic;
        Priorities priorities{};
        bool platformAvailable = false;
        bool requiresAttachment = false;
        std::string_view unavailableDetail{};
        InitializeCallback initialize = nullptr;
        AttachCallback attach = nullptr;
        CaptureAttachmentCallback captureAttachment = nullptr;
        MessageCallback handleMessage = nullptr;
        DetachCallback detach = nullptr;
    };

    /// @brief Returns the build-generated backend module catalog in deterministic registration order.
    [[nodiscard]] std::span<const Module> modules() noexcept;
} // namespace GameWIP::Input::Internal::Backends
