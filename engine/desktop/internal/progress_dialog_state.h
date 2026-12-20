/// @file progress_dialog_state.h
/// @brief Private portable state for ProgressDialog.

#pragma once

#include "desktop/dialogs.h"
#include "desktop/types.h"

#include <cstdint>
#include <memory>

namespace GameWIP::Desktop::Platform
{
    struct ProgressDialogData;

    struct ProgressDialogDataDeleter
    {
        void operator()(ProgressDialogData *data) const noexcept;
    };
} // namespace GameWIP::Desktop::Platform

namespace GameWIP::Desktop::Internal
{
    /// @brief Stable portable state for one owner-thread progress dialog.
    struct ProgressDialogState
    {
        // Native ownership and deferred cleanup
        std::unique_ptr<Platform::ProgressDialogData, Platform::ProgressDialogDataDeleter> platform;
        ProgressDialogState *deferredCleanupNext = nullptr;     ///< Intrusive owner-thread cleanup chain.
        ProgressDialogState *pendingOwnerRestoreNext = nullptr; ///< Intrusive owner re-enable retry chain.
        std::uint64_t ownerToken = 0;                           ///< Stable calling-thread identity for cross-thread queries.
        Types::WindowId ownerId;

        // Dialog progress and cancellation
        Types::Dialogs::Progress::Mode mode = Types::Dialogs::Progress::Mode::Indeterminate;
        double progress = 0.0;
        bool showProgressIndicator = true;
        bool cancelable = false;
        bool blocksOwner = true;
        bool cancelRequested = false;

        // Pending native finalization
        bool nativeDestroyedPendingFinalize = false; ///< Native dialog is gone; portable close still must run.
        bool ownerRestorePending = false;            ///< Owner re-enable is queued for dispatcher retry.
    };

    struct ProgressDialogAccess
    {
        [[nodiscard]] static ProgressDialogState *state(ProgressDialog &dialog) noexcept
        {
            return dialog.state_.get();
        }

        [[nodiscard]] static const ProgressDialogState *state(const ProgressDialog &dialog) noexcept
        {
            return dialog.state_.get();
        }
    };
} // namespace GameWIP::Desktop::Internal
