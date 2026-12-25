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
    /// @brief Connects one Input system to one or more Desktop Windows.
    /// @details The attachment borrows every Window and the shared System. They must
    /// remain alive until their surfaces are detached. Attach, detach, capture,
    /// Window message pumping, and attachment destruction must run on their shared
    /// owner thread. Capture polls selected platform backends once per Input frame.
    /// Windows uses one process-wide Raw Input registration with no fixed target;
    /// another library in the process can replace that registration.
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

        /// @brief Adds an open Desktop Window to the shared Input system.
        /// @param system Input system that receives the observations.
        /// @param window Window whose native event stream supplies input.
        /// @return A runtime surface identity for the Window.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::SurfaceId> attach(System &system, GameWIP::Desktop::Window &window) noexcept;

        /// @brief Detaches one surface while keeping other attached Windows active.
        [[nodiscard]] GameWIP::Status::Types::Result<void> detach(Types::SurfaceId surface) noexcept;

        /// @brief Detaches the current Window and Input connection.
        /// @return Operation status.
        [[nodiscard]] GameWIP::Status::Types::Result<void> detach() noexcept;

        /// @brief Reports whether the Input system is attached to at least one open Window.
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

        /// @brief Returns the runtime surface associated with one attached Window.
        /// @return Surface identity while attached, or an invalid ID otherwise.
        [[nodiscard]] Types::SurfaceId surfaceId(const GameWIP::Desktop::Window &window) const noexcept;

    private:
        std::unique_ptr<Desktop::Internal::AttachmentState> impl_{};
    };
} // namespace GameWIP::Input
