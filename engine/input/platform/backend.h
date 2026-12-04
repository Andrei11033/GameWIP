/// @file backend.h
/// @brief Private platform attachment hooks used by the portable Input core.

#pragma once

namespace GameWIP::Input::Internal
{
    struct SystemState;
}

namespace GameWIP::Input::Platform
{
    /// @brief Lifecycle callbacks installed by an attached platform source.
    struct BackendHooks
    {
        // Attachment lifecycle callbacks
        using Callback = void (*)(Internal::SystemState &, void *) noexcept;

        Callback beforeCapture = nullptr;
        Callback close = nullptr;

        // Callback state
        void *context = nullptr;
    };
} // namespace GameWIP::Input::Platform
