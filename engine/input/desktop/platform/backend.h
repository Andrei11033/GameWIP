/// @file backend.h
/// @brief Minimal platform contract for attaching Input to a Desktop Window.

#pragma once

#include "desktop/window.h"
#include "input/system.h"
#include "input/types.h"
#include "status/result.h"

#include <memory>
#include <vector>

namespace GameWIP::Input::Desktop::Internal
{
    struct AttachmentState;
}

namespace GameWIP::Input::Desktop::Platform
{
    /// @brief Native resources and borrowed Window/System references for one attachment.
    struct AttachmentData;

    /// @brief Destroys one selected platform's attachment state.
    struct AttachmentDataDeleter
    {
        void operator()(AttachmentData *data) const noexcept;
    };

    using AttachmentDataOwner = std::unique_ptr<AttachmentData, AttachmentDataDeleter>;

    // Attachment lifecycle and state
    /// @brief Attaches an open Input system to an open Window on the owner thread.
    /// @details The backend owns native resources and borrows both arguments until detach.
    /// Native errors are translated to the shared status vocabulary.
    [[nodiscard]] GameWIP::Status::Types::Status attach(Internal::AttachmentState &state, System &system, GameWIP::Desktop::Window &window) noexcept;

    /// @brief Removes callbacks and native resources; a detached state succeeds.
    [[nodiscard]] GameWIP::Status::Types::Status detach(Internal::AttachmentState &state) noexcept;

    /// @brief Reports whether Input and the Window remain connected.
    [[nodiscard]] bool isAttached(const Internal::AttachmentState &state) noexcept;

    // Backend status and text surface
    /// @brief Copies the current availability status for the selected Input backends.
    [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> backends(const Internal::AttachmentState &state) noexcept;

    /// @brief Returns the text-input surface while the attachment is active.
    [[nodiscard]] Types::SurfaceId surfaceId(const Internal::AttachmentState &state) noexcept;
} // namespace GameWIP::Input::Desktop::Platform
