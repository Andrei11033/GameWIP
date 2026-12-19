/// @file attachment.h
/// @brief Platform-neutral attachment of Input to a Desktop Window.

#pragma once

#include "desktop/window.h"
#include "input/desktop/input_desktop_export.h"
#include "input/system.h"

#include <memory>
#include <vector>

namespace GameWIP::Input::Desktop::Internal
{
    struct AttachmentState;
}

namespace GameWIP::Input
{
    /// @brief Connects an Input system to an existing Desktop Window.
    /// @details The attachment borrows the Window and System. Both must remain alive
    /// until detach completes. Attach, detach, capture, Window message pumping,
    /// and attachment destruction must run on their shared owner thread. Capture
    /// polls the selected platform backends before publishing each frame. Windows
    /// supports one active attachment per process because Raw Input registrations
    /// have one target window per device class.
    class INPUT_DESKTOP_EXPORT Attachment final
    {
    public:
        /// @brief Creates a detached Input attachment.
        Attachment() noexcept;

        /// @brief Detaches the Input source as best-effort cleanup.
        /// @details Call detach explicitly when its status matters.
        ~Attachment() noexcept;

        Attachment(const Attachment &) = delete;

        Attachment &operator=(const Attachment &) = delete;

        Attachment(Attachment &&) = delete;

        Attachment &operator=(Attachment &&) = delete;

        // ------------------------------------------------------------
        // Attachment lifecycle
        // ------------------------------------------------------------

        /// @brief Attaches an open Input system to an open Desktop Window.
        /// @param system Input system that receives the observations.
        /// @param window Window whose native event stream supplies input.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> attach(System &system, GameWIP::Desktop::Window &window) noexcept;

        /// @brief Detaches the current Window and Input connection.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> detach() noexcept;

        /// @brief Reports whether the Input system is attached to an open Window.
        [[nodiscard]] bool isAttached() const noexcept;

        // ------------------------------------------------------------
        // Backend status
        // ------------------------------------------------------------

        /// @brief Copies the current status of window-bound platform backends.
        /// @return One status per backend on success.
        [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> backends() const noexcept;

        // ------------------------------------------------------------
        // Input surface
        // ------------------------------------------------------------

        /// @brief Returns the text-input surface associated with the Window.
        /// @return Surface identity while attached, or an invalid ID otherwise.
        [[nodiscard]] Types::SurfaceId surfaceId() const noexcept;

    private:
        std::unique_ptr<Desktop::Internal::AttachmentState> impl_{};
    };
} // namespace GameWIP::Input
