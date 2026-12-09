/// @file provider_registry.cpp
/// @brief Owns provider callback registration and capture order.

#include "input/internal/provider_registry.h"
#include "input/internal/backend_writer.h"
#include "input/internal/profiling.h"
#include "input/internal/system_state.h"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <new>
#include <string>
#include <string_view>
#include <thread>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using RegistrationResult = GameWIP::Status::Types::Result<std::uint64_t>;

        [[nodiscard]] RegistrationResult failure(Code code) noexcept
        {
            return RegistrationResult::failure(Status(code));
        }

    } // namespace

    bool backendSelected(const Types::Configuration &configuration, Types::BackendKind backend) noexcept
    {
        if(!configuration.enabledBackends.has_value())
        {
            return true;
        }

        const auto &enabledBackends = *configuration.enabledBackends;
        return std::find(enabledBackends.begin(), enabledBackends.end(), backend) != enabledBackends.end();
    }

    RegistrationResult registerProvider(SystemState &state, Backends::Hooks hooks, std::shared_ptr<void> contextLifetime) noexcept
    {
        if(!state.open)
        {
            return failure(Code::NotOpen);
        }

        if(state.ownerThread != std::this_thread::get_id() || state.providerDispatchActive || state.closing)
        {
            return failure(Code::ResourceBusy);
        }

        if(hooks.capture == nullptr && hooks.stop == nullptr)
        {
            return failure(Code::InvalidArgument);
        }

        if(state.nextProviderToken == 0)
        {
            return failure(Code::SizeLimitExceeded);
        }

        try
        {
            const std::uint64_t token = state.nextProviderToken;
            state.providers.push_back({.token = token, .hooks = hooks, .contextLifetime = std::move(contextLifetime)});
            if(hooks.backend.has_value())
            {
                const Status priorityStatus = registerBackendPriority(state, *hooks.backend, hooks.priorities);
                if(!priorityStatus.ok())
                {
                    state.providers.pop_back();
                    return failure(priorityStatus.code());
                }
            }
            ++state.nextProviderToken;
            return RegistrationResult::success(token);
        }
        catch(const std::bad_alloc &)
        {
            return failure(Code::OutOfMemory);
        }
    }

    Status registerBackendPriority(SystemState &state, Types::BackendKind backend, Backends::Priorities priorities) noexcept
    {
        if(!state.open)
        {
            return Status(Code::NotOpen);
        }
        if(state.ownerThread != std::this_thread::get_id() || state.closing)
        {
            return Status(Code::ResourceBusy);
        }

        const auto existing = std::find_if(
            state.backendPriorities.begin(),
            state.backendPriorities.end(),
            [backend](const BackendPriorityRegistration &entry)
            {
                return entry.backend == backend;
            });
        if(existing != state.backendPriorities.end())
        {
            return {};
        }
        if(state.nextBackendRegistrationOrder == 0)
        {
            return Status(Code::SizeLimitExceeded);
        }

        try
        {
            state.backendPriorities.push_back({
                .backend = backend,
                .priorities = priorities,
                .registrationOrder = state.nextBackendRegistrationOrder,
            });
            ++state.nextBackendRegistrationOrder;
            return {};
        }
        catch(const std::bad_alloc &)
        {
            return Status(Code::OutOfMemory);
        }
    }

    BackendPriorityRegistration backendPriority(const SystemState &state, Types::BackendKind backend) noexcept
    {
        const auto found = std::find_if(
            state.backendPriorities.begin(),
            state.backendPriorities.end(),
            [backend](const BackendPriorityRegistration &entry)
            {
                return entry.backend == backend;
            });
        return found == state.backendPriorities.end()
                   ? BackendPriorityRegistration{
                         .backend = backend,
                         .registrationOrder = std::numeric_limits<std::uint64_t>::max(),
                     }
                   : *found;
    }

    Status unregisterProvider(SystemState &state, std::uint64_t token) noexcept
    {
        if(!state.open)
        {
            return Status(Code::NotOpen);
        }

        if(state.ownerThread != std::this_thread::get_id() || state.providerDispatchActive || state.closing)
        {
            return Status(Code::ResourceBusy);
        }

        const auto provider = std::find_if(
            state.providers.begin(),
            state.providers.end(),
            [token](const ProviderRegistration &entry)
            {
                return entry.token == token;
            });
        if(provider == state.providers.end())
        {
            return Status(Code::NotFound);
        }

        state.providers.erase(provider);
        return {};
    }

    Status setBackendStatus(SystemState &state, Types::BackendKind backend, Types::BackendStatus status, std::string_view detail) noexcept
    {
        try
        {
            const auto existing = std::find_if(
                state.backendStatuses.begin(),
                state.backendStatuses.end(),
                [backend](const Types::BackendInfo &entry)
                {
                    return entry.backend == backend;
                });
            if(existing != state.backendStatuses.end())
            {
                existing->status = status;
                existing->detail.assign(detail);
                return {};
            }

            state.backendStatuses.push_back({.backend = backend, .status = status, .detail = std::string(detail)});
            return {};
        }
        catch(const std::bad_alloc &)
        {
            return Status(Code::OutOfMemory);
        }
    }

    Status captureProviders(SystemState &state) noexcept
    {
        if(state.providerDispatchActive)
        {
            return Status(Code::ResourceBusy);
        }

        state.providerDispatchActive = true;
        Status firstFailure{};
        BackendWriter writer{state};
        for(const ProviderRegistration &provider : state.providers)
        {
            if(provider.hooks.capture == nullptr)
            {
                continue;
            }

            GAMEWIP_INPUT_PROFILE_ZONE("Input Provider");
            GAMEWIP_INPUT_PROFILE_TEXT(provider.hooks.failureContext);
            const Status captureStatus = provider.hooks.capture(writer, provider.hooks.context);
            if(!captureStatus.ok())
            {
                writer.markDiscontinuity();
                state.recordBackendFailure(
                    provider.hooks.backend,
                    std::nullopt,
                    provider.hooks.failureContext.empty() ? std::string_view{"Provider capture callback failed"} : provider.hooks.failureContext,
                    captureStatus);
                if(firstFailure.ok())
                {
                    firstFailure = captureStatus;
                }
            }
        }
        state.providerDispatchActive = false;
        return firstFailure;
    }

    Status initializeBackends(SystemState &state) noexcept
    {
        GAMEWIP_INPUT_PROFILE_ZONE("Initialize Input Backends");
        state.backendStatuses.clear();

        for(const Backends::Module &module : Backends::modules())
        {
            const bool enabled = backendSelected(state.configuration, module.backend);
            if(!enabled)
            {
                const Status status = setBackendStatus(state, module.backend, Types::BackendStatus::Disabled);
                if(!status.ok())
                {
                    return status;
                }
                continue;
            }

            if(!module.platformAvailable)
            {
                const Status status = setBackendStatus(state, module.backend, Types::BackendStatus::Unsupported, module.unavailableDetail);
                if(!status.ok())
                {
                    return status;
                }
                continue;
            }

            const Status priorityStatus = registerBackendPriority(state, module.backend, module.priorities);
            if(!priorityStatus.ok())
            {
                return priorityStatus;
            }

            if(module.requiresAttachment)
            {
                const Status status = setBackendStatus(state, module.backend, Types::BackendStatus::NotAttached, "Requires Input::Attachment");
                if(!status.ok())
                {
                    return status;
                }
                continue;
            }

            if(module.initialize == nullptr)
            {
                const Status status = setBackendStatus(
                    state,
                    module.backend,
                    Types::BackendStatus::Unsupported,
                    module.unavailableDetail.empty() ? std::string_view{"No system provider is registered"} : module.unavailableDetail);
                if(!status.ok())
                {
                    return status;
                }
                continue;
            }

            const Status initializeStatus = module.initialize(state);
            if(initializeStatus.ok())
            {
                const auto statusEntry = std::find_if(
                    state.backendStatuses.begin(),
                    state.backendStatuses.end(),
                    [&module](const Types::BackendInfo &entry)
                    {
                        return entry.backend == module.backend;
                    });
                if(statusEntry == state.backendStatuses.end())
                {
                    const Status status = setBackendStatus(state, module.backend, Types::BackendStatus::Enabled);
                    if(!status.ok())
                    {
                        return status;
                    }
                }
                continue;
            }

            if(initializeStatus.code() == Code::OutOfMemory)
            {
                return initializeStatus;
            }

            if(initializeStatus.code() == Code::Unsupported)
            {
                const Status status = setBackendStatus(state, module.backend, Types::BackendStatus::Unavailable, module.unavailableDetail);
                if(!status.ok())
                {
                    return status;
                }
                continue;
            }

            state.recordBackendFailure(module.backend, std::nullopt, "Backend initialization failed", initializeStatus);
            const GameWIP::Status::Types::Diagnostic *diagnostic = initializeStatus.diagnostic();
            const std::string_view detail = diagnostic == nullptr ? std::string_view{"Backend initialization failed"} : diagnostic->message;
            const Status status = setBackendStatus(state, module.backend, Types::BackendStatus::Failed, detail);
            if(!status.ok())
            {
                return status;
            }
        }

        return {};
    }

    Status stopProviders(SystemState &state) noexcept
    {
        if(state.providerDispatchActive)
        {
            return Status(Code::ResourceBusy);
        }

        state.providerDispatchActive = true;
        Status firstFailure{};
        for(std::size_t index = state.providers.size(); index > 0;)
        {
            --index;
            ProviderRegistration &provider = state.providers[index];
            const Status stopStatus = provider.hooks.stop == nullptr ? Status{} : provider.hooks.stop(provider.hooks.context);
            if(stopStatus.ok())
            {
                state.providers.erase(state.providers.begin() + static_cast<std::ptrdiff_t>(index));
            }
            else if(firstFailure.ok())
            {
                firstFailure = stopStatus;
            }
        }
        state.providerDispatchActive = false;
        return firstFailure;
    }
} // namespace GameWIP::Input::Internal
