/// @file progress.cpp
/// @brief Modeless Win32 implementation of ProgressDialog.

#include "desktop/internal/results.h"
#include "desktop/platform/dialogs.h"

#include "desktop/internal/desktop_test_hooks.h"
#include "desktop/internal/window_state.h"
#include "desktop/platform/win32/internal/test_hooks.h"
#include "desktop/platform/win32/internal/window_backend.h"
#include "desktop/platform/win32/internal/unicode.h"

#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <new>
#include <string>
#include <utility>

namespace GameWIP::Desktop::Platform
{
    namespace Win32TestHooks = GameWIP::Desktop::Internal::TestHooks::Win32;

    /// ------------------------------------------------------------
    /// Native progress-window state and lifecycle helpers
    /// ------------------------------------------------------------

    struct ProgressDialogData;

    namespace
    {
        constexpr wchar_t kProgressClassName[] = L"GameWIP.Desktop.ProgressDialog";
        constexpr int kProgressRange = 10000;
        constexpr int kCancelControlId = 1;

        std::mutex progressClassMutex;
        std::size_t progressClassUsers = 0;
        HINSTANCE progressClassInstance = nullptr;
        bool progressClassOwned = false;

        [[nodiscard]] GameWIP::Status::Types::Status acquireProgressClass(HINSTANCE instance) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status releaseProgressClass() noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status layoutProgressWindow(ProgressDialogData &data, UINT dpi) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status restoreOwnerAfterRemoval(const ProgressDialogState &state) noexcept;
        void queueProgressOwnerRestore(ProgressDialogState &state) noexcept;
        void cancelProgressOwnerRestore(ProgressDialogState &state) noexcept;
        [[nodiscard]] ProgressCloseResult finalizeNative(ProgressDialogState &state, bool restoreOwner) noexcept;
        void abandonNativeForThreadExit(ProgressDialogState &state) noexcept;
        void rollbackProgressOpenBestEffort(ProgressDialogState &state) noexcept;
    } // namespace

    /// @brief Owns one modeless progress HWND and its child controls.
    struct ProgressDialogData
    {
        // Dialog ownership
        ProgressDialogState *owner = nullptr;
        HWND nativeOwner = nullptr;
        DWORD ownerThreadId = 0;

        // Native window and controls
        HINSTANCE instance = nullptr;
        HWND handle = nullptr;
        HWND heading = nullptr;
        HWND message = nullptr;
        HWND progress = nullptr;
        HWND cancel = nullptr;

        // Registration and teardown state
        bool classReferenceHeld = false;
        bool registered = false;
        bool blockingOwner = false;
        bool destroying = false;
    };

    namespace
    {
        /// @brief Scales baseline dialog layout units to the requested DPI.
        [[nodiscard]] LONG scaled(int value, UINT dpi) noexcept
        {
            return MulDiv(value, static_cast<int>(dpi), static_cast<int>(kBaselineDpi));
        }

        /// @brief Reflows progress controls after creation or a DPI transition.
        GameWIP::Status::Types::Status layoutProgressWindow(ProgressDialogData &data, UINT dpi) noexcept
        {
            if(data.handle == nullptr)
            {
                return GameWIP::Status::Types::Status{};
            }

            RECT client{};

            if(GetClientRect(data.handle, &client) == FALSE)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "GetClientRect ProgressDialog");
            }

            const LONG margin = scaled(18, dpi);
            const LONG gap = scaled(10, dpi);
            const LONG headingHeight = scaled(26, dpi);
            const LONG messageHeight = scaled(40, dpi);
            const LONG progressHeight = scaled(20, dpi);
            const LONG buttonWidth = scaled(90, dpi);
            const LONG buttonHeight = scaled(28, dpi);
            const LONG width = std::max<LONG>(0, client.right - client.left - margin * 2);
            LONG top = margin;

            if(MoveWindow(data.heading, margin, top, width, headingHeight, TRUE) == FALSE)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "MoveWindow ProgressDialog heading");
            }
            top += headingHeight + gap;

            if(MoveWindow(data.message, margin, top, width, messageHeight, TRUE) == FALSE)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "MoveWindow ProgressDialog message");
            }
            top += messageHeight;

            if(data.progress != nullptr)
            {
                top += gap;
                if(MoveWindow(data.progress, margin, top, width, progressHeight, TRUE) == FALSE)
                {
                    return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "MoveWindow ProgressDialog progress");
                }
            }

            if(data.cancel != nullptr)
            {
                if(MoveWindow(
                       data.cancel,
                       client.right - margin - buttonWidth,
                       client.bottom - margin - buttonHeight,
                       buttonWidth,
                       buttonHeight,
                       TRUE) == FALSE)
                {
                    return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "MoveWindow ProgressDialog cancel");
                }
            }

            return GameWIP::Status::Types::Status{};
        }

        /// @brief Handles progress cancellation, DPI layout, and unexpected HWND destruction.
        [[nodiscard]] LRESULT CALLBACK progressWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            auto *data = reinterpret_cast<ProgressDialogData *>(GetWindowLongPtrW(window, GWLP_USERDATA));

            if(message == WM_NCCREATE)
            {
                auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
                data = static_cast<ProgressDialogData *>(create->lpCreateParams);
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR previous = SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(data));
                const DWORD error = GetLastError();

                if(previous == 0 && error != ERROR_SUCCESS)
                {
                    return FALSE;
                }
                data->handle = window;
            }

            if(data == nullptr)
            {
                return DefWindowProcW(window, message, wParam, lParam);
            }

            switch(message)
            {
            case WM_COMMAND:
                if(LOWORD(wParam) == kCancelControlId && data->owner != nullptr && data->owner->cancelable)
                {
                    data->owner->cancelRequested = true;
                    return 0;
                }
                break;
            case WM_CLOSE:
                if(data->owner != nullptr && data->owner->cancelable)
                {
                    data->owner->cancelRequested = true;
                }

                return 0;
            case WM_DPICHANGED:
            {
                const auto *suggested = reinterpret_cast<const RECT *>(lParam);

                if(SetWindowPos(
                       window,
                       nullptr,
                       suggested->left,
                       suggested->top,
                       suggested->right - suggested->left,
                       suggested->bottom - suggested->top,
                       SWP_NOACTIVATE | SWP_NOZORDER) == FALSE)
                {
                    recordPumpFailure(
                        statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "SetWindowPos ProgressDialog DPI"));
                }
                const GameWIP::Status::Types::Status layout = layoutProgressWindow(*data, HIWORD(wParam));

                if(!layout.ok())
                {
                    recordPumpFailure(layout);
                }

                return 0;
            }

            case WM_NCDESTROY:
            {
                const bool unexpected = !data->destroying;
                SetWindowLongPtrW(window, GWLP_USERDATA, 0);
                data->handle = nullptr;
                data->heading = nullptr;
                data->message = nullptr;
                data->progress = nullptr;
                data->cancel = nullptr;

                if(unexpected && data->owner != nullptr)
                {
                    ProgressDialogState &state = *data->owner;
                    const bool blocked = data->blockingOwner;
                    data->blockingOwner = false;

                    if(data->registered)
                    {
                        unregisterOpenProgressDialog(state);
                        data->registered = false;
                    }

                    if(blocked && data->nativeOwner != nullptr)
                    {
                        const std::uint64_t ownerId = state.ownerId.value;
                        queueProgressOwnerRestore(state);
                        // This is only a wake: the intrusive dispatcher chain already owns the
                        // restoration obligation, so a failed post cannot strand the owner.
                        bool postFailed = false;
                        DWORD postError = ERROR_SUCCESS;
#if DESKTOP_INTERNAL_TEST_HOOKS
                        postFailed = Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::ProgressOwnerRestoreWake);

                        if(postFailed)
                        {
                            postError = ERROR_NOT_ENOUGH_MEMORY;
                        }
#endif
                        if(!postFailed)
                        {
                            const UINT restoreMessage = ensureProgressOwnerRestoreMessage();

                            if(restoreMessage == 0)
                            {
                                postFailed = true;
                                postError = progressOwnerRestoreMessageError();
                            }
                            else
                            {
                                SetLastError(ERROR_SUCCESS);

                                if(PostMessageW(
                                       data->nativeOwner,
                                       restoreMessage,
                                       static_cast<WPARAM>(static_cast<std::uint32_t>(ownerId)),
                                       static_cast<LPARAM>(static_cast<std::uint32_t>(ownerId >> 32U))) == FALSE)
                                {
                                    postFailed = true;
                                    postError = GetLastError();
                                }
                            }
                        }

                        if(postFailed)
                        {
                            recordPumpFailure(statusFromWin32(
                                GameWIP::Status::Types::Code::Interrupted,
                                postError == ERROR_SUCCESS ? ERROR_FUNCTION_FAILED : postError,
                                "PostMessageW ProgressDialog owner restore"));
                        }
                    }
                    state.cancelRequested = false;
                    state.nativeDestroyedPendingFinalize = true;
                }
                break;
            }
            default:
                break;
            }

            return DefWindowProcW(window, message, wParam, lParam);
        }

        [[nodiscard]] GameWIP::Status::Types::Status acquireProgressClass(HINSTANCE instance) noexcept
        {
            std::scoped_lock lock(progressClassMutex);

            if(progressClassUsers != 0)
            {
                ++progressClassUsers;
                return GameWIP::Status::Types::Status{};
            }

            WNDCLASSEXW windowClass{};
            windowClass.cbSize = sizeof(windowClass);
            windowClass.lpfnWndProc = progressWindowProc;
            windowClass.hInstance = instance;
            windowClass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            windowClass.lpszClassName = kProgressClassName;
#if DESKTOP_INTERNAL_TEST_HOOKS
            if(Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::ProgressClassRegistration))
            {
                return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::OpenFailed);
            }

#endif
            if(RegisterClassExW(&windowClass) == 0)
            {
                const DWORD nativeCode = GetLastError();

                if(nativeCode != ERROR_CLASS_ALREADY_EXISTS)
                {
                    return statusFromWin32(GameWIP::Status::Types::Code::OpenFailed, nativeCode, "RegisterClassExW ProgressDialog");
                }
                progressClassOwned = false;
            }
            else
            {
                progressClassOwned = true;
            }
            progressClassInstance = instance;
            progressClassUsers = 1;
            return GameWIP::Status::Types::Status{};
        }

        [[nodiscard]] GameWIP::Status::Types::Status releaseProgressClass() noexcept
        {
            std::scoped_lock lock(progressClassMutex);

            if(progressClassUsers == 0)
            {
                return GameWIP::Status::Types::Status{};
            }
            --progressClassUsers;

            if(progressClassUsers != 0 || !progressClassOwned)
            {
                return GameWIP::Status::Types::Status{};
            }

#if DESKTOP_INTERNAL_TEST_HOOKS
            if(Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::ProgressClassRelease))
            {
                ++progressClassUsers;
                return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::CloseFailed);
            }

#endif
            if(UnregisterClassW(kProgressClassName, progressClassInstance) == FALSE)
            {
                ++progressClassUsers;
                return statusFromWin32(GameWIP::Status::Types::Code::CloseFailed, GetLastError(), "UnregisterClassW ProgressDialog");
            }

            progressClassOwned = false;
            progressClassInstance = nullptr;
            return GameWIP::Status::Types::Status{};
        }

        [[nodiscard]] GameWIP::Status::Types::Status convertProgressText(std::string_view text, std::wstring &wide) noexcept
        {
            try
            {
                DWORD nativeCode = ERROR_SUCCESS;

                if(!utf8ToUtf16(text, wide, nativeCode))
                {
                    return GameWIP::Desktop::Internal::statusFor(
                        unicodeConversionError(nativeCode, GameWIP::Status::Types::Code::EncodingFailed),
                        nativeCode,
                        GameWIP::Desktop::Internal::NativeCodeDomain::Win32Error);
                }
                return GameWIP::Status::Types::Status{};
            }
            catch(const std::bad_alloc &)
            {
                return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::OutOfMemory);
            }
            catch(...)
            {
                return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::Unknown);
            }
        }

        [[nodiscard]] GameWIP::Status::Types::Status setNativeText(HWND control, std::string_view text) noexcept
        {
#if DESKTOP_INTERNAL_TEST_HOOKS
            if(Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::ProgressMutation))
            {
                return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::NativeFailure);
            }

#endif
            std::wstring wide;
            GameWIP::Status::Types::Status status = convertProgressText(text, wide);

            if(!status.ok())
            {
                return status;
            }

            SetLastError(ERROR_SUCCESS);

            if(SetWindowTextW(control, wide.c_str()) == FALSE)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "SetWindowTextW ProgressDialog");
            }

            return GameWIP::Status::Types::Status{};
        }

        [[nodiscard]] GameWIP::Status::Types::Status applyProgressMode(ProgressDialogState &state, Types::Dialogs::Progress::Mode mode) noexcept
        {
#if DESKTOP_INTERNAL_TEST_HOOKS
            if(Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::ProgressMutation))
            {
                return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::NativeFailure);
            }

#endif
            ProgressDialogData &data = *state.platform;
            if(data.progress == nullptr)
            {
                return GameWIP::Status::Types::Status{};
            }
            LONG_PTR style = 0;
            const GameWIP::Status::Types::Status queryStatus =
                queryWindowLong(data.progress, GWL_STYLE, style, "GetWindowLongPtrW ProgressDialog mode");

            if(!queryStatus.ok())
            {
                return queryStatus;
            }

            const ULONG_PTR styleBits = static_cast<ULONG_PTR>(style);
            const ULONG_PTR marqueeStyle = static_cast<ULONG_PTR>(PBS_MARQUEE);
            const LONG_PTR requestedStyle =
                static_cast<LONG_PTR>(mode == Types::Dialogs::Progress::Mode::Indeterminate ? styleBits | marqueeStyle : styleBits & ~marqueeStyle);
            SetLastError(ERROR_SUCCESS);
            const LONG_PTR previous = SetWindowLongPtrW(data.progress, GWL_STYLE, requestedStyle);
            const DWORD error = GetLastError();

            if(previous == 0 && error != ERROR_SUCCESS)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, error, "SetWindowLongPtrW ProgressDialog mode");
            }

            if(mode == Types::Dialogs::Progress::Mode::Indeterminate)
            {
                SendMessageW(data.progress, PBM_SETMARQUEE, TRUE, 30);
            }
            else
            {
                SendMessageW(data.progress, PBM_SETMARQUEE, FALSE, 0);
                const int position = static_cast<int>(std::lround(state.progress * kProgressRange));
                SendMessageW(data.progress, PBM_SETPOS, static_cast<WPARAM>(position), 0);
            }

            if(SetWindowPos(data.progress, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER) == FALSE)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, GetLastError(), "SetWindowPos ProgressDialog mode");
            }

            return GameWIP::Status::Types::Status{};
        }

        /// @brief Re-enables a blocked Window after its last blocking progress dialog is gone.
        GameWIP::Status::Types::Status restoreOwnerAfterRemoval(const ProgressDialogState &state) noexcept
        {
            WindowState *owner = resolveWindowId(state.ownerId);

            if(owner != nullptr && state.platform && owner->platform && owner->platform->handle == state.platform->nativeOwner &&
               !owner->platform->destroying && IsWindow(owner->platform->handle) != FALSE && !windowHasBlockingProgressDialog(*owner))
            {
                EnableWindow(owner->platform->handle, owner->interactionEnabled ? TRUE : FALSE);

                if(IsWindowEnabled(owner->platform->handle) != (owner->interactionEnabled ? TRUE : FALSE))
                {
                    return statusFromWin32(
                        GameWIP::Status::Types::Code::NativeFailure,
                        ERROR_FUNCTION_FAILED,
                        "EnableWindow ProgressDialog owner restore");
                }
            }

            return GameWIP::Status::Types::Status{};
        }

        /// @brief Adds one unexpected-owner-loss restoration to the dispatcher retry chain.
        void queueProgressOwnerRestore(ProgressDialogState &state) noexcept
        {
            if(state.ownerRestorePending)
            {
                return;
            }

            Dispatcher &current = dispatcher();
            state.pendingOwnerRestoreNext = current.pendingProgressOwnerRestoreHead;
            current.pendingProgressOwnerRestoreHead = &state;
            state.ownerRestorePending = true;
        }

        /// @brief Removes a pending owner-restoration record before normal close completes.
        void cancelProgressOwnerRestore(ProgressDialogState &state) noexcept
        {
            if(!state.ownerRestorePending)
            {
                return;
            }

            ProgressDialogState **link = &dispatcher().pendingProgressOwnerRestoreHead;

            while(*link != nullptr && *link != &state)
            {
                link = &(*link)->pendingOwnerRestoreNext;
            }

            if(*link == &state)
            {
                *link = state.pendingOwnerRestoreNext;
            }
            state.pendingOwnerRestoreNext = nullptr;
            state.ownerRestorePending = false;
        }

        /// @brief Destroys native progress resources and reports whether portable cleanup completed.
        [[nodiscard]] ProgressCloseResult finalizeNative(ProgressDialogState &state, bool restoreOwner) noexcept
        {
            // Restore an owner retained after unexpected native destruction.
            if(state.ownerRestorePending && restoreOwner)
            {
                GameWIP::Status::Types::Status restore = restoreOwnerAfterRemoval(state);

                if(!restore.ok())
                {
                    return Internal::result(std::move(restore), false);
                }
            }
            cancelProgressOwnerRestore(state);

            // Destroy the live window before releasing state reachable by its procedure.
            if(!state.platform)
            {
                state.nativeDestroyedPendingFinalize = true;
                state.cancelRequested = false;
                return Internal::result(GameWIP::Status::Types::Status{}, true);
            }
            ProgressDialogData &data = *state.platform;

            if(data.handle != nullptr)
            {
#if DESKTOP_INTERNAL_TEST_HOOKS
                if(Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::Close))
                {
                    return Internal::result(GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::CloseFailed), false);
                }
#endif
                data.destroying = true;

                if(DestroyWindow(data.handle) == FALSE)
                {
                    data.destroying = false;
                    return Internal::result(
                        statusFromWin32(GameWIP::Status::Types::Code::CloseFailed, GetLastError(), "DestroyWindow ProgressDialog"),
                        false);
                }
            }

            // Remove dispatcher tracking and restore owner interaction.
            if(data.registered)
            {
                unregisterOpenProgressDialog(state);
                data.registered = false;
            }
            const bool blocked = data.blockingOwner;
            data.blockingOwner = false;

            if(blocked && restoreOwner)
            {
                GameWIP::Status::Types::Status restore = restoreOwnerAfterRemoval(state);

                if(!restore.ok())
                {
                    queueProgressOwnerRestore(state);
                    return Internal::result(std::move(restore), false);
                }
            }
            state.cancelRequested = false;
            state.nativeDestroyedPendingFinalize = true;

            // Release the shared window class before freeing native state.
            if(data.classReferenceHeld)
            {
                GameWIP::Status::Types::Status status = releaseProgressClass();

                if(!status.ok())
                {
                    return Internal::result(std::move(status), false);
                }
                data.classReferenceHeld = false;
            }
            state.platform.reset();
            return Internal::result(GameWIP::Status::Types::Status{}, true);
        }

        /// @brief Detaches thread-exit native state without deleting storage still reachable by HWNDs.
        void abandonNativeForThreadExit(ProgressDialogState &state) noexcept
        {
            if(!state.platform)
            {
                state.cancelRequested = false;
                state.nativeDestroyedPendingFinalize = true;
                return;
            }
            ProgressDialogData &data = *state.platform;

            if(data.registered)
            {
                unregisterOpenProgressDialog(state);
                data.registered = false;
            }
            data.blockingOwner = false;

            if(data.handle != nullptr)
            {
                data.owner = nullptr;
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR previous = SetWindowLongPtrW(data.handle, GWLP_USERDATA, 0);
                const DWORD error = GetLastError();

                if(previous == 0 && error != ERROR_SUCCESS)
                {
                    // This exceptional terminal path deliberately retains the allocation: a
                    // live HWND could otherwise dereference freed GWLP_USERDATA. Ordinary
                    // checked and deferred cleanup prevents this fail-safe leak. Thread exit
                    // destroys its HWNDs, while registered-class bookkeeping remains owned by
                    // process/module teardown rather than by the thread.
                    [[maybe_unused]] ProgressDialogData *const leakedData = state.platform.release();
                    state.cancelRequested = false;
                    state.nativeDestroyedPendingFinalize = true;
                    return;
                }
                data.handle = nullptr;
            }

            // A failed terminal close cannot safely unregister a class that may
            // still own an HWND; process/module teardown retains that class bookkeeping.
            data.classReferenceHeld = false;
            state.cancelRequested = false;
            state.nativeDestroyedPendingFinalize = true;
            state.platform.reset();
        }

        /// @brief Rolls back a partially opened progress dialog while preserving the original failure.
        void rollbackProgressOpenBestEffort(ProgressDialogState &state) noexcept
        {
            // The original open failure remains authoritative; unresolved native state stays
            // owned by retained/deferred cleanup when best-effort finalization cannot finish.
            static_cast<void>(finalizeNative(state, true));
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Native deleters and dispatcher ownership
    /// ------------------------------------------------------------

    /// @brief Finalizes a progress allocation only after its HWND and class references are safe.
    void ProgressDialogDataDeleter::operator()(ProgressDialogData *data) const noexcept
    {
        if(data == nullptr)
        {
            return;
        }

        // Detach portable callback ownership before native teardown.
        ProgressDialogState *portableOwner = data->owner;
        data->owner = nullptr;
        const bool onOwnerThread = data->ownerThreadId == GetCurrentThreadId();
        const auto finalizePortableFallback = [&] noexcept
        {
            if(!onOwnerThread || portableOwner == nullptr)
            {
                return;
            }

            if(data->registered)
            {
                unregisterOpenProgressDialog(*portableOwner);
                data->registered = false;
            }
            const bool blocked = data->blockingOwner;
            data->blockingOwner = false;

            if(blocked)
            {
                static_cast<void>(restoreOwnerAfterRemoval(*portableOwner));
            }
        };

        if(data->handle != nullptr)
        {
            if(!onOwnerThread)
            {
                // This exceptional terminal fallback deliberately leaks storage because a live
                // HWND can still dereference GWLP_USERDATA. Ordinary dispatcher transfer owns
                // and finalizes this cleanup before deletion is considered.
                return;
            }
            data->destroying = true;

            if(DestroyWindow(data->handle) == FALSE)
            {
                data->destroying = false;
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR previous = SetWindowLongPtrW(data->handle, GWLP_USERDATA, 0);
                const DWORD error = GetLastError();

                if(previous == 0 && error != ERROR_SUCCESS)
                {
                    // Keep the allocation for the same live-HWND safety invariant above.
                    finalizePortableFallback();
                    return;
                }
                data->handle = nullptr;
                // The detached live HWND keeps the process class reference.
                data->classReferenceHeld = false;
            }
        }
        finalizePortableFallback();

        if(data->classReferenceHeld)
        {
            if(!releaseProgressClass().ok())
            {
                // Terminal fail-safe: retain the allocation rather than deleting state while the class reference could not be released safely.
                return;
            }
            data->classReferenceHeld = false;
        }
        delete data;
    }

    /// @brief Retries owner restoration records retained by the current dispatcher.
    void restorePendingProgressOwners(Dispatcher &current) noexcept
    {
        ProgressDialogState **link = &current.pendingProgressOwnerRestoreHead;

        while(*link != nullptr)
        {
            ProgressDialogState &state = **link;

            if(!state.ownerRestorePending || !state.platform)
            {
                *link = state.pendingOwnerRestoreNext;
                state.pendingOwnerRestoreNext = nullptr;
                state.ownerRestorePending = false;
                continue;
            }

            WindowState *owner = resolveWindowId(state.ownerId);
            const HWND expectedOwner = state.platform->nativeOwner;

            if(owner == nullptr || !owner->platform || owner->platform->handle != expectedOwner || owner->platform->destroying ||
               IsWindow(expectedOwner) == FALSE)
            {
                *link = state.pendingOwnerRestoreNext;
                state.pendingOwnerRestoreNext = nullptr;
                state.ownerRestorePending = false;
                continue;
            }

            if(windowHasBlockingProgressDialog(*owner))
            {
                link = &state.pendingOwnerRestoreNext;
                continue;
            }

            const GameWIP::Status::Types::Status status = restoreOwnerAfterRemoval(state);

            if(!status.ok())
            {
                recordPumpFailure(status);
                link = &state.pendingOwnerRestoreNext;
                continue;
            }
            *link = state.pendingOwnerRestoreNext;
            state.pendingOwnerRestoreNext = nullptr;
            state.ownerRestorePending = false;
        }
    }

    /// @brief Returns the native thread identity associated with a progress dialog.
    DWORD progressOwnerNativeThreadId(const ProgressDialogState &state) noexcept
    {
        return state.platform ? state.platform->ownerThreadId : 0;
    }

    /// @brief Creates and publishes the modeless native progress dialog.
    GameWIP::Status::Types::Status openProgress(ProgressDialogState &state, const Types::Dialogs::Progress::Description &description) noexcept
    {
        try
        {
            // Convert user text before acquiring native resources.
            std::wstring title;
            std::wstring heading;
            std::wstring message;
            GameWIP::Status::Types::Status status = convertProgressText(description.title, title);

            if(!status.ok())
            {
                return status;
            }

            status = convertProgressText(description.heading, heading);

            if(!status.ok())
            {
                return status;
            }

            status = convertProgressText(description.message, message);

            if(!status.ok())
            {
                return status;
            }

            // Bind the native dialog to its owner and acquire the shared class.
            auto data = std::unique_ptr<ProgressDialogData, ProgressDialogDataDeleter>(new ProgressDialogData);
            data->owner = &state;
            data->ownerThreadId = GetCurrentThreadId();
            data->instance = GetModuleHandleW(nullptr);

            if(state.ownerId.isValid())
            {
                WindowState *owner = resolveWindowId(state.ownerId);

                if(owner == nullptr || !owner->platform || owner->platform->handle == nullptr)
                {
                    return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::NotOpen);
                }
                data->nativeOwner = owner->platform->handle;
            }

            status = acquireProgressClass(data->instance);

            if(!status.ok())
            {
                return status;
            }
            data->classReferenceHeld = true;
            state.platform = std::move(data);
            ProgressDialogData &native = *state.platform;

            // Initialize common controls only when the optional progress indicator is shown.
            INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS};

            if(description.showProgressIndicator && InitCommonControlsEx(&controls) == FALSE)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::OpenFailed, GetLastError(), "InitCommonControlsEx");
            }
            const UINT dpi = native.nativeOwner != nullptr ? dpiForWindow(native.nativeOwner) : dpiForWindow(nullptr);
            const int height = description.showProgressIndicator ? (description.cancelable ? 190 : 160) : (description.cancelable ? 150 : 120);
            RECT bounds{0, 0, scaled(460, dpi), scaled(height, dpi)};

            if(AdjustWindowRectExForDpi(&bounds, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, 0, dpi) == FALSE)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::OpenFailed, GetLastError(), "AdjustWindowRectExForDpi ProgressDialog");
            }

            // Create and register the top-level dialog.
#if DESKTOP_INTERNAL_TEST_HOOKS
            const bool failNativeCreation = Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::NativeCreation);
#else
            constexpr bool failNativeCreation = false;
#endif
            native.handle = failNativeCreation ? nullptr
                                               : CreateWindowExW(
                                                     0,
                                                     kProgressClassName,
                                                     title.c_str(),
                                                     WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN,
                                                     CW_USEDEFAULT,
                                                     CW_USEDEFAULT,
                                                     bounds.right - bounds.left,
                                                     bounds.bottom - bounds.top,
                                                     native.nativeOwner,
                                                     nullptr,
                                                     native.instance,
                                                     &native);

            if(failNativeCreation)
            {
                SetLastError(ERROR_GEN_FAILURE);
            }

            if(native.handle == nullptr)
            {
                return statusFromWin32(GameWIP::Status::Types::Code::OpenFailed, GetLastError(), "CreateWindowExW ProgressDialog");
            }
            registerOpenProgressDialog(state);
            native.registered = true;

            // Create child controls and preserve the first native failure.
            DWORD controlCreationError = ERROR_SUCCESS;
            native.heading = CreateWindowExW(
                0,
                L"STATIC",
                heading.c_str(),
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                0,
                0,
                0,
                0,
                native.handle,
                nullptr,
                native.instance,
                nullptr);

            if(native.heading == nullptr && controlCreationError == ERROR_SUCCESS)
            {
                controlCreationError = GetLastError();

                if(controlCreationError == ERROR_SUCCESS)
                {
                    controlCreationError = ERROR_FUNCTION_FAILED;
                }
            }
            native.message = CreateWindowExW(
                0,
                L"STATIC",
                message.c_str(),
                WS_CHILD | WS_VISIBLE | SS_LEFT,
                0,
                0,
                0,
                0,
                native.handle,
                nullptr,
                native.instance,
                nullptr);

            if(native.message == nullptr && controlCreationError == ERROR_SUCCESS)
            {
                controlCreationError = GetLastError();

                if(controlCreationError == ERROR_SUCCESS)
                {
                    controlCreationError = ERROR_FUNCTION_FAILED;
                }
            }
            if(description.showProgressIndicator)
            {
                native.progress =
                    CreateWindowExW(0, PROGRESS_CLASSW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, native.handle, nullptr, native.instance, nullptr);

                if(native.progress == nullptr && controlCreationError == ERROR_SUCCESS)
                {
                    controlCreationError = GetLastError();

                    if(controlCreationError == ERROR_SUCCESS)
                    {
                        controlCreationError = ERROR_FUNCTION_FAILED;
                    }
                }
            }

            if(description.cancelable)
            {
                native.cancel = CreateWindowExW(
                    0,
                    L"BUTTON",
                    L"Cancel",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                    0,
                    0,
                    0,
                    0,
                    native.handle,
                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCancelControlId)),
                    native.instance,
                    nullptr);

                if(native.cancel == nullptr && controlCreationError == ERROR_SUCCESS)
                {
                    controlCreationError = GetLastError();

                    if(controlCreationError == ERROR_SUCCESS)
                    {
                        controlCreationError = ERROR_FUNCTION_FAILED;
                    }
                }
            }

            if(native.heading == nullptr || native.message == nullptr || (description.showProgressIndicator && native.progress == nullptr) ||
               (description.cancelable && native.cancel == nullptr))
            {
                return statusFromWin32(
                    GameWIP::Status::Types::Code::OpenFailed,
                    controlCreationError == ERROR_SUCCESS ? ERROR_FUNCTION_FAILED : controlCreationError,
                    "create ProgressDialog controls");
            }

            // Configure fonts and initialize the progress range.
            HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
            SendMessageW(native.heading, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            SendMessageW(native.message, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

            if(native.cancel != nullptr)
            {
                SendMessageW(native.cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            }
            if(native.progress != nullptr)
            {
                SendMessageW(native.progress, PBM_SETRANGE32, 0, kProgressRange);
            }

            // Apply the initial mode and layout.
            status = applyProgressMode(state, state.mode);

            if(!status.ok())
            {
                rollbackProgressOpenBestEffort(state);
                return status;
            }

            status = layoutProgressWindow(*state.platform, dpi);

            if(!status.ok())
            {
                rollbackProgressOpenBestEffort(state);
                return status;
            }

            // Block the Window owner only after native setup is complete.
            if(state.ownerId.isValid() && state.blocksOwner)
            {
#if DESKTOP_INTERNAL_TEST_HOOKS
                if(Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::ProgressOwnerBlocking))
                {
                    rollbackProgressOpenBestEffort(state);
                    return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::NativeFailure);
                }
#endif
                EnableWindow(state.platform->nativeOwner, FALSE);

                if(IsWindowEnabled(state.platform->nativeOwner) != FALSE)
                {
                    rollbackProgressOpenBestEffort(state);
                    return statusFromWin32(GameWIP::Status::Types::Code::NativeFailure, ERROR_FUNCTION_FAILED, "EnableWindow ProgressDialog owner");
                }
                state.platform->blockingOwner = true;
            }

            // Show the completed dialog without activating it.
            ShowWindow(state.platform->handle, SW_SHOWNOACTIVATE);

            if(UpdateWindow(state.platform->handle) == FALSE)
            {
                status = statusFromWin32(GameWIP::Status::Types::Code::OpenFailed, GetLastError(), "UpdateWindow ProgressDialog");
                rollbackProgressOpenBestEffort(state);
                return status;
            }
            state.nativeDestroyedPendingFinalize = false;
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            rollbackProgressOpenBestEffort(state);
            return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::OutOfMemory);
        }
        catch(...)
        {
            rollbackProgressOpenBestEffort(state);
            return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::Unknown);
        }
    }

    /// @brief Closes native progress resources when called by their owner thread.
    ProgressCloseResult closeProgress(ProgressDialogState &state) noexcept
    {
        if(!state.platform)
        {
            return Internal::result(GameWIP::Status::Types::Status{}, true);
        }

        if(state.platform->ownerThreadId != GetCurrentThreadId())
        {
            return Internal::result(GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::ResourceBusy), false);
        }
        return finalizeNative(state, true);
    }

    /// @brief Performs destructor-safe progress cleanup, deferring owner-thread work when needed.
    bool closeProgressBestEffort(ProgressDialogState &state) noexcept
    {
        if(!state.platform)
        {
            return true;
        }

        if(state.platform->ownerThreadId == GetCurrentThreadId())
        {
            const ProgressCloseResult result = finalizeNative(state, true);
            return result.hasValue() && result.value();
        }

        if((state.platform->handle == nullptr || IsWindow(state.platform->handle) == FALSE) && !state.platform->registered &&
           !state.platform->blockingOwner)
        {
            if(state.platform->classReferenceHeld)
            {
                const GameWIP::Status::Types::Status status = releaseProgressClass();

                if(!status.ok())
                {
                    return false;
                }
                state.platform->classReferenceHeld = false;
            }
            state.platform.reset();
            state.nativeDestroyedPendingFinalize = true;
            state.cancelRequested = false;
            return true;
        }

        return false;
    }

    /// @brief Finalizes progress state during dispatcher teardown.
    void finalizeProgressForDispatcherExit(ProgressDialogState &state) noexcept
    {
        const ProgressCloseResult result = finalizeNative(state, false);

        if(!result.hasValue() || !result.value())
        {
            abandonNativeForThreadExit(state);
        }
    }

    /// @brief Closes or defers progress dialogs whose Window owner is being destroyed.
    GameWIP::Status::Types::Status notifyProgressOwnerLoss(WindowState &owner) noexcept
    {
        Dispatcher &current = dispatcher();

        if(!current.progressDialogs)
        {
            return GameWIP::Status::Types::Status{};
        }

        std::size_t index = 0;

        while(current.progressDialogs && index < current.progressDialogs->size())
        {
            ProgressDialogState *state = (*current.progressDialogs)[index];

            if(state != nullptr && state->ownerId == owner.id)
            {
                ProgressCloseResult result = finalizeNative(*state, false);

                if(!result.hasValue() || !result.value())
                {
                    return result.status();
                }
                continue;
            }
            ++index;
        }

        return GameWIP::Status::Types::Status{};
    }

    /// @brief Performs non-reporting progress cleanup for Window destruction paths.
    void notifyProgressOwnerLossBestEffort(WindowState &owner) noexcept
    {
        Dispatcher &current = dispatcher();

        if(!current.progressDialogs)
        {
            return;
        }

        std::size_t index = 0;

        while(current.progressDialogs && index < current.progressDialogs->size())
        {
            ProgressDialogState *state = (*current.progressDialogs)[index];

            if(state != nullptr && state->ownerId == owner.id)
            {
                const ProgressCloseResult result = finalizeNative(*state, false);

                if((!result.hasValue() || !result.value()) && state->platform && state->platform->registered)
                {
                    ++index;
                }
                continue;
            }
            ++index;
        }
    }

    /// @brief Returns whether any live progress dialog currently blocks the Window.
    bool windowHasBlockingProgressDialog(const WindowState &window) noexcept
    {
        Dispatcher &current = dispatcher();

        if(!current.progressDialogs)
        {
            return false;
        }

        for(const ProgressDialogState *state : *current.progressDialogs)
        {
            if(state != nullptr && state->platform && !state->nativeDestroyedPendingFinalize && state->ownerId == window.id && state->blocksOwner &&
               state->platform->blockingOwner)
            {
                return true;
            }
        }

        return false;
    }

    /// @brief Applies a new native progress-dialog title.
    GameWIP::Status::Types::Status setProgressTitle(ProgressDialogState &state, std::string_view title) noexcept
    {
        return setNativeText(state.platform->handle, title);
    }

    /// @brief Applies a new native progress-dialog heading.
    GameWIP::Status::Types::Status setProgressHeading(ProgressDialogState &state, std::string_view heading) noexcept
    {
        return setNativeText(state.platform->heading, heading);
    }

    /// @brief Applies a new native progress-dialog message.
    GameWIP::Status::Types::Status setProgressMessage(ProgressDialogState &state, std::string_view message) noexcept
    {
        return setNativeText(state.platform->message, message);
    }

    /// @brief Applies progress mode and restores the prior mode if native mutation fails.
    GameWIP::Status::Types::Status setProgressMode(ProgressDialogState &state, Types::Dialogs::Progress::Mode mode) noexcept
    {
        GameWIP::Status::Types::Status status = applyProgressMode(state, mode);
        if(!status.ok())
        {
            const GameWIP::Status::Types::Status rollback = applyProgressMode(state, state.mode);

            if(!rollback.ok())
            {
                recordPumpFailure(rollback);
            }
        }

        return status;
    }

    /// @brief Applies a determinate progress value to the native control.
    GameWIP::Status::Types::Status setProgressValue(ProgressDialogState &state, double progress) noexcept
    {
#if DESKTOP_INTERNAL_TEST_HOOKS
        if(Internal::consumeFailure(GameWIP::Desktop::Internal::TestHooks::FailurePoint::ProgressMutation))
        {
            return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::NativeFailure);
        }

#endif
        if(state.platform->progress != nullptr && state.mode == Types::Dialogs::Progress::Mode::Determinate)
        {
            const int position = static_cast<int>(std::lround(progress * kProgressRange));
            SendMessageW(state.platform->progress, PBM_SETPOS, static_cast<WPARAM>(position), 0);
        }

        return GameWIP::Status::Types::Status{};
    }

#if DESKTOP_INTERNAL_TEST_HOOKS
    namespace
    {
        [[nodiscard]] Win32TestHooks::NativePixelRect nativeRect(HWND window) noexcept
        {
            RECT rect{};

            if(window == nullptr || GetWindowRect(window, &rect) == FALSE)
            {
                return {};
            }

            return {
                .x = rect.left,
                .y = rect.top,
                .width = static_cast<std::uint32_t>(std::max<LONG>(0, rect.right - rect.left)),
                .height = static_cast<std::uint32_t>(std::max<LONG>(0, rect.bottom - rect.top))};
        }

        [[nodiscard]] std::wstring nativeText(HWND window)
        {
            const int length = window != nullptr ? GetWindowTextLengthW(window) : 0;

            if(length <= 0)
            {
                return {};
            }
            std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
            const int copied = GetWindowTextW(window, text.data(), length + 1);
            text.resize(static_cast<std::size_t>(std::max(0, copied)));
            return text;
        }

        [[nodiscard]] GameWIP::Status::Types::Status requireTestProgress(const ProgressDialogState *state) noexcept
        {
            if(state == nullptr || !state->platform || state->platform->handle == nullptr)
            {
                return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::NotOpen);
            }
            return state->platform->ownerThreadId == GetCurrentThreadId()
                       ? GameWIP::Status::Types::Status{}
                       : GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::ResourceBusy);
        }
    } // namespace

} // namespace GameWIP::Desktop::Platform

namespace GameWIP::Desktop::Internal::Win32
{
    using namespace GameWIP::Desktop::Platform;
    using namespace GameWIP::Desktop::Internal;
    namespace Win32TestHooks = GameWIP::Desktop::Internal::TestHooks::Win32;

    Win32TestHooks::ProgressDialogNativeSnapshot inspectProgressDialog(const ProgressDialogState *state) noexcept
    {
        Win32TestHooks::ProgressDialogNativeSnapshot snapshot;

        if(state == nullptr)
        {
            return snapshot;
        }
        snapshot.nativeDestroyedPendingFinalize = state->nativeDestroyedPendingFinalize;

        if(!state->platform)
        {
            return snapshot;
        }

        try
        {
            const ProgressDialogData &data = *state->platform;

            // Read native controls and their geometry.
            snapshot.nativeWindow = data.handle != nullptr && IsWindow(data.handle) != FALSE;
            snapshot.cancelControl = data.cancel != nullptr && IsWindow(data.cancel) != FALSE;
            snapshot.windowBounds = nativeRect(data.handle);
            snapshot.progressBounds = nativeRect(data.progress);

            // Copy visible text while the native controls are alive.
            snapshot.title = nativeText(data.handle);
            snapshot.heading = nativeText(data.heading);
            snapshot.message = nativeText(data.message);

            // Read the current progress state.
            if(data.progress != nullptr)
            {
                snapshot.rangeMinimum = static_cast<int>(SendMessageW(data.progress, PBM_GETRANGE, TRUE, 0));
                snapshot.rangeMaximum = static_cast<int>(SendMessageW(data.progress, PBM_GETRANGE, FALSE, 0));
                snapshot.position = static_cast<int>(SendMessageW(data.progress, PBM_GETPOS, 0, 0));
                SetLastError(ERROR_SUCCESS);
                const LONG_PTR style = GetWindowLongPtrW(data.progress, GWL_STYLE);

                if(style != 0 || GetLastError() == ERROR_SUCCESS)
                {
                    snapshot.marquee = (static_cast<ULONG_PTR>(style) & static_cast<ULONG_PTR>(PBS_MARQUEE)) != 0;
                }
            }

            // Preserve registration and teardown state.
            snapshot.registered = data.registered;
            snapshot.classReferenceHeld = data.classReferenceHeld;
            snapshot.blockingOwner = data.blockingOwner;
        }
        catch(...)
        {
            return {};
        }

        return snapshot;
    }

    GameWIP::Status::Types::Status requestProgressDialogCancel(ProgressDialogState *state) noexcept
    {
        const GameWIP::Status::Types::Status status = requireTestProgress(state);

        if(!status.ok())
        {
            return status;
        }

        if(state->platform->cancel == nullptr)
        {
            return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::Unsupported);
        }

        SendMessageW(
            state->platform->handle,
            WM_COMMAND,
            MAKEWPARAM(kCancelControlId, BN_CLICKED),
            reinterpret_cast<LPARAM>(state->platform->cancel));
        return GameWIP::Status::Types::Status{};
    }

    GameWIP::Status::Types::Status requestProgressDialogClose(ProgressDialogState *state) noexcept
    {
        const GameWIP::Status::Types::Status status = requireTestProgress(state);

        if(!status.ok())
        {
            return status;
        }

        SendMessageW(state->platform->handle, WM_CLOSE, 0, 0);
        return GameWIP::Status::Types::Status{};
    }

    GameWIP::Status::Types::Status destroyNativeProgressDialog(ProgressDialogState *state) noexcept
    {
        const GameWIP::Status::Types::Status status = requireTestProgress(state);

        if(!status.ok())
        {
            return status;
        }

        return DestroyWindow(state->platform->handle) != FALSE
                   ? GameWIP::Status::Types::Status{}
                   : statusFromWin32(GameWIP::Status::Types::Code::CloseFailed, GetLastError(), "DestroyWindow ProgressDialog test hook");
    }

    GameWIP::Status::Types::Status simulateProgressDialogDpiChange(
        ProgressDialogState *state,
        Win32TestHooks::NativePixelRect suggestedBounds,
        std::uint32_t dpi) noexcept
    {
        const GameWIP::Status::Types::Status status = requireTestProgress(state);

        if(!status.ok())
        {
            return status;
        }

        constexpr auto maximumLong = std::numeric_limits<LONG>::max();

        if(dpi == 0 || suggestedBounds.width > static_cast<std::uint32_t>(maximumLong) ||
           suggestedBounds.height > static_cast<std::uint32_t>(maximumLong) ||
           suggestedBounds.x > maximumLong - static_cast<LONG>(suggestedBounds.width) ||
           suggestedBounds.y > maximumLong - static_cast<LONG>(suggestedBounds.height))
        {
            return GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::InvalidArgument);
        }

        RECT suggested{
            suggestedBounds.x,
            suggestedBounds.y,
            suggestedBounds.x + static_cast<LONG>(suggestedBounds.width),
            suggestedBounds.y + static_cast<LONG>(suggestedBounds.height)};
        SendMessageW(state->platform->handle, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&suggested));
        return GameWIP::Status::Types::Status{};
    }

    std::size_t activeProgressDialogCount() noexcept
    {
        Dispatcher &current = dispatcher();
        return current.progressDialogs ? current.progressDialogs->size() : 0;
    }

    std::size_t deferredProgressDialogCount() noexcept
    {
        Dispatcher &current = dispatcher();
        std::scoped_lock lock(current.deferredMutex);
        std::size_t count = 0;

        for(const ProgressDialogState *state = current.deferredProgressDialogCleanupHead.get(); state != nullptr; state = state->deferredCleanupNext)
        {
            ++count;
        }

        return count;
    }

    std::size_t progressDialogClassReferenceCount() noexcept
    {
        std::scoped_lock lock(progressClassMutex);
        return progressClassUsers;
    }

#endif
} // namespace GameWIP::Desktop::Platform
