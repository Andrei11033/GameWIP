/// @file provider_registry.h
/// @brief Private registration and dispatch for System-owned input providers.
#pragma once

#include "input/types.h"
#include "input/backends/backend.h"
#include "status/result.h"

#include <cstdint>
#include <memory>
#include <string_view>

namespace GameWIP::Input::Internal
{
    struct SystemState;

    /// @brief Returns whether configuration selects one backend; an unset list enables every discovered module.
    [[nodiscard]] bool backendSelected(const Types::Configuration &configuration, Types::BackendKind backend) noexcept;

    struct ProviderRegistration
    {
        std::uint64_t token = 0;
        Backends::Hooks hooks{};
        std::shared_ptr<void> contextLifetime{};
    };

    struct BackendPriorityRegistration
    {
        Types::BackendKind backend = Types::BackendKind::Synthetic;
        Backends::Priorities priorities{};
        std::uint64_t registrationOrder = 0;
    };

    /// @brief Registers one provider for the current open System session.
    [[nodiscard]] GameWIP::Status::Types::Result<std::uint64_t> registerProvider(
        SystemState &state,
        Backends::Hooks hooks,
        std::shared_ptr<void> contextLifetime = {}) noexcept;

    /// @brief Removes one provider registration without invoking its stop callback.
    [[nodiscard]] GameWIP::Status::Types::Status unregisterProvider(SystemState &state, std::uint64_t token) noexcept;

    /// @brief Declares one enabled backend's field priorities and registration order.
    [[nodiscard]] GameWIP::Status::Types::Status registerBackendPriority(
        SystemState &state,
        Types::BackendKind backend,
        Backends::Priorities priorities) noexcept;

    /// @brief Returns a backend's declared priority and registration order.
    [[nodiscard]] BackendPriorityRegistration backendPriority(const SystemState &state, Types::BackendKind backend) noexcept;

    /// @brief Updates one backend's availability status, adding its entry if needed.
    [[nodiscard]] GameWIP::Status::Types::Status setBackendStatus(
        SystemState &state,
        Types::BackendKind backend,
        Types::BackendStatus status,
        std::string_view detail = {}) noexcept;

    /// @brief Captures every registered provider, continuing after an individual provider failure.
    [[nodiscard]] GameWIP::Status::Types::Status captureProviders(SystemState &state) noexcept;

    /// @brief Applies the selected modules' priorities, statuses, and system-provider startup callbacks.
    [[nodiscard]] GameWIP::Status::Types::Status initializeBackends(SystemState &state) noexcept;

    /// @brief Stops providers in reverse registration order and removes those that stopped successfully.
    [[nodiscard]] GameWIP::Status::Types::Status stopProviders(SystemState &state) noexcept;
} // namespace GameWIP::Input::Internal
