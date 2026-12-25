/// @file attachment.h
/// @brief Private Win32 attachment used by the platform-neutral Input API.
#pragma once

#include "input/system.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace GameWIP::Input::Internal::Win32
{
    struct AttachmentState;
}

namespace GameWIP::Input::Internal
{
    class BackendWriter;
}

namespace GameWIP::Input::Platform::Win32
{
    /// @brief Connects an Input system to a caller-owned Win32 window.
    /// @details Available on Windows; the caller owns the window
    /// and forwards its messages; the attachment does not create or subclass the
    /// window or start a worker thread. It enables available Raw Input,
    /// DirectInput, window-message, and Precision Touchpad backends by default.
    /// System::open starts the selected window-independent HID, XInput, and
    /// GameInput providers. When selected, HID can also use this attachment to
    /// receive Raw Input reports for interfaces Windows will not open directly.
    /// Confidently identified sources are grouped while controls remain
    /// individually addressable; raw reports can be retained for opaque HID devices.
    class Attachment final
    {
    public:
        /// @brief Creates a detached Win32 attachment.
        INPUT_EXPORT Attachment() noexcept;

        /// @brief Detaches the native source as best-effort cleanup.
        /// @details The destructor does not report a detach failure. Call detach explicitly when the status matters.
        INPUT_EXPORT ~Attachment() noexcept;

        Attachment(const Attachment &) = delete;

        Attachment &operator=(const Attachment &) = delete;

        Attachment(Attachment &&) = delete;

        Attachment &operator=(Attachment &&) = delete;

        // ------------------------------------------------------------
        // Attachment lifecycle
        // ------------------------------------------------------------

        /// @brief Registers the caller-owned window for Windows input delivery.
        /// @param system Open owner-thread-affine System to receive native values.
        /// @param windowHandle HWND represented as an opaque pointer.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> attach(System &system, void *windowHandle) noexcept;

        /// @brief Rebinds window-owned providers to another caller-owned Win32 window.
        /// @details Used when the current Desktop attachment anchor is detached while other surfaces remain.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> rebindWindow(System &system, void *windowHandle) noexcept;

        /// @brief Detaches the current native source.
        /// @return Operation status.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> detach() noexcept;

        /// @brief Reports whether a native source is attached.
        /// @return `true` while the attachment owns a live System connection.
        [[nodiscard]] INPUT_EXPORT bool isAttached() const noexcept;

        // ------------------------------------------------------------
        // Backend status
        // ------------------------------------------------------------

        /// @brief Copies the current availability status for the Win32 input backends.
        /// @return One status per backend on success.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<std::vector<Types::BackendInfo>> backends() const noexcept;

        // ------------------------------------------------------------
        // Window message and text surface
        // ------------------------------------------------------------

        /// @brief Returns the text-input surface associated with the attached window.
        /// @return Surface identity while attached, or an invalid ID otherwise.
        [[nodiscard]] INPUT_EXPORT Types::SurfaceId surfaceId() const noexcept;

        /// @brief Forwards one window message to the native input backend.
        /// @param message Win32 message identifier.
        /// @param wParam Message word parameter.
        /// @param lParam Message long parameter.
        /// @return Message status and whether the backend consumed it.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<bool> handleMessage(
            std::uint32_t message,
            std::uint64_t wParam,
            std::int64_t lParam) noexcept;

        /// @brief Forwards one message from a registered Window surface.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<bool> handleMessage(
            std::uint32_t message,
            std::uint64_t wParam,
            std::int64_t lParam,
            Types::SurfaceId surface) noexcept;

        /// @brief Forwards one message with the native window that received it.
        /// @details Used by the multi-window Desktop adapter for APIs, such as IME composition, that require the current HWND.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<bool> handleMessage(
            std::uint32_t message,
            std::uint64_t wParam,
            std::int64_t lParam,
            Types::SurfaceId surface,
            void *windowHandle) noexcept;

        /// @brief Invalidates held controls last observed on one detached surface.
        [[nodiscard]] INPUT_EXPORT GameWIP::Status::Types::Result<void> invalidateSurface(Types::SurfaceId surface) noexcept;

    private:
        [[nodiscard]] GameWIP::Status::Types::Status attachStatus(System &system, void *windowHandle) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status detachStatus() noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status backendsStatus(std::vector<Types::BackendInfo> &outBackends) const noexcept;
        [[nodiscard]] GameWIP::Status::Types::Status handleMessageStatus(
            std::uint32_t message,
            std::uint64_t wParam,
            std::int64_t lParam,
            Types::SurfaceId surface,
            void *windowHandle,
            bool &outHandled) noexcept;
        static GameWIP::Status::Types::Status captureProvider(::GameWIP::Input::Internal::BackendWriter &writer, void *context) noexcept;
        [[nodiscard]] static GameWIP::Status::Types::Status stopProvider(void *context) noexcept;

        std::shared_ptr<::GameWIP::Input::Internal::Win32::AttachmentState> impl_{};
    };
} // namespace GameWIP::Input::Platform::Win32
