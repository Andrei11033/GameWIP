/// @file provider.cpp
/// @brief Registers and manages the Win32 XInput provider lifecycle.

#include "input/backends/xinput/win32/backend_policy.h"
#include "input/backends/xinput/win32/internal/provider.h"

#include "input/internal/provider_registry.h"
#include "input/internal/system_state.h"

#include <memory>
#include <new>

namespace GameWIP::Input::Platform::Win32
{
    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        [[nodiscard]] Status captureXInputProvider(Internal::BackendWriter &writer, void *context) noexcept
        {
            auto *provider = static_cast<XInputProviderState *>(context);
            return provider == nullptr ? Status(Code::InvalidArgument) : pollXInput(*provider, writer);
        }

        Status stopXInputProvider(void *context) noexcept
        {
            if(auto *provider = static_cast<XInputProviderState *>(context); provider != nullptr)
            {
                releaseXInput(*provider);
            }
            return {};
        }
    } // namespace

    Status registerXInputProvider(Internal::SystemState &state) noexcept
    {
        try
        {
            auto provider = std::make_shared<XInputProviderState>();
            provider->devices.reserve(XInputProviderState::kMaximumXInputDevices);
            loadXInput(*provider);
            if(provider->xinputGetState == nullptr)
            {
                return Status(Code::Unsupported);
            }

            provider->xinputEnabled = true;
            Internal::BackendWriter writer{state};
            const Status initialPoll = pollXInput(*provider, writer);
            if(initialPoll.code() == Code::OutOfMemory)
            {
                releaseXInput(*provider);
                return initialPoll;
            }
            if(!initialPoll.ok())
            {
                writer.recordBackendFailure(Types::BackendKind::XInput, initialPoll, "Initial XInput poll failed");
            }

            const auto registration = Internal::registerProvider(
                state,
                GameWIP::Input::Internal::Backends::Hooks{
                    .capture = &captureXInputProvider,
                    .stop = &stopXInputProvider,
                    .backend = Types::BackendKind::XInput,
                    .priorities = Internal::Backends::XInput::Win32::kPriorities,
                    .failureContext = "XInput capture failed",
                    .context = provider.get(),
                },
                provider);
            if(!registration.ok())
            {
                releaseXInput(*provider);
                return registration.status();
            }

            return Internal::setBackendStatus(state, Types::BackendKind::XInput, Types::BackendStatus::Enabled);
        }
        catch(const std::bad_alloc &)
        {
            return Status(Code::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Platform::Win32
