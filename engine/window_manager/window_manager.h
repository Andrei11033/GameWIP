/// @file window_manager.h
/// @brief Top-level coordination for Desktop windows, Input, and Action.

#pragma once

#include "action/action.h"
#include "desktop/window.h"
#include "input/system.h"
#include "status/result.h"

#if defined(__has_include)
#if __has_include("window_manager/window_manager_export.h")
#include "window_manager/window_manager_export.h"
#endif
#endif
#ifndef WINDOW_MANAGER_EXPORT
#define WINDOW_MANAGER_EXPORT
#endif

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace GameWIP::WindowManager
{
    /// @brief Passive public values used by WindowManager.
    namespace Types
    {
        /// @brief Window role used by manager policy.
        enum class WindowRole : std::uint8_t
        {
            Main,     ///< The application's main game window; only one may be open per Manager.
            Auxiliary ///< An additional window that closes independently by default.
        };

        /// @brief Window-bound Input attachment policy for generic open().
        enum class InputAttachmentPolicy : std::uint8_t
        {
            Automatic, ///< Attach Main and action-configured windows; leave other Auxiliary windows unattached.
            Attach,    ///< Attach this window to the Manager's shared Input session.
            None       ///< Do not attach this window; global device input may still be captured for Action.
        };

        /// @brief Action worker placement.
        enum class ActionWorkerMode : std::uint8_t
        {
            Shared,   ///< Update processors on one shared worker; the default low-overhead choice.
            Dedicated ///< Give this processor a worker so independent processors can update in parallel.
        };

        /// @brief Native close-request policy for one managed window.
        enum class ClosePolicy : std::uint8_t
        {
            RoleDefault, ///< Main requests close all managed windows; Auxiliary requests close itself.
            Manual       ///< Report the request and keep the window open until the caller closes it.
        };

        /// @brief Configures one Input system before the Manager opens it.
        /// @details Called on the Manager's Desktop/Input owner thread. The context is borrowed and must outlive the Manager.
        using InputSetupCallback = GameWIP::Status::Types::Result<void> (*)(Input::System &, void *);

        /// @brief Manager-wide Input and Action worker defaults.
        struct Settings
        {
            Input::Types::Configuration input{};                      ///< Shared Input session configuration.
            ActionWorkerMode actionWorker = ActionWorkerMode::Shared; ///< Default worker mode for Action processors.
            InputSetupCallback inputSetup = nullptr;                  ///< Optional pre-open Input extension/configuration callback.
            void *inputSetupContext = nullptr;                         ///< Borrowed context passed to inputSetup.
        };

        /// @brief Action map and optional profile for one window's processor.
        struct ActionSettings
        {
            Action::Map map{};                        ///< Immutable action definitions and callbacks.
            std::optional<Action::Profile> profile{}; ///< Editable profile; omitted uses the map's default profile.
            std::optional<bool> includeDeviceWide{};  ///< Override the role default for controller and other unscoped events.
            std::optional<ActionWorkerMode> worker{}; ///< Override Settings::actionWorker for this processor.
        };

        /// @brief Result of opening one managed window.
        /// @details Window creation failure is returned by Result. Requested Input and Action failures leave the window open and are reported here.
        struct OpenResult
        {
            Desktop::Types::WindowId window{};                             ///< Manager and Desktop identity for the open window.
            WindowRole role = WindowRole::Auxiliary;                       ///< Main or Auxiliary role.
            std::optional<Input::Types::SurfaceId> inputSurface{};         ///< Runtime surface when window-bound Input attached.
            std::optional<GameWIP::Status::Types::Status> inputFailure{};  ///< Input startup or attachment failure, when any.
            std::optional<GameWIP::Status::Types::Status> actionFailure{}; ///< Action profile, processor, or worker startup failure, when any.
            std::vector<Input::Types::BackendInfo> inputBackends{};        ///< Backend status snapshot after the open attempt.
        };

        /// @brief Snapshot of manager-owned Window identity and attached subsystems.
        struct WindowInfo
        {
            Desktop::Types::WindowId id{};                         ///< Desktop identity for the current lifetime.
            WindowRole role = WindowRole::Auxiliary;               ///< Manager policy role.
            std::optional<Input::Types::SurfaceId> inputSurface{}; ///< Runtime Input surface, when attached.
            bool hasActionProcessor = false;                       ///< Whether an Action processor is managed for this window.
        };

        /// @brief Native close request observed by Manager, whether handled automatically or manually.
        struct CloseRequest
        {
            Desktop::Types::WindowId window{}; ///< Window with the pending close request.
        };

        /// @brief Borrowed latest Input data available during withInput().
        struct InputContext
        {
            const Input::System &system;                       ///< Shared Input session; valid only for the callback.
            const Input::Types::Frame &frame;                  ///< Latest published frame; check UpdateResult::inputCaptured for freshness.
            std::span<const Input::Types::DeviceInfo> devices; ///< Current device descriptors; valid only for the callback.
            Action::Types::Seconds elapsed{};                  ///< Elapsed time supplied to the most recent Manager::update().
        };

        /// @brief Borrowed Input data available during withActionProcessor().
        struct ActionContext
        {
            const Input::Types::Frame &frame;                  ///< Latest captured frame; valid only for the callback.
            std::span<const Input::Types::DeviceInfo> devices; ///< Current device descriptors; valid only for the callback.
            Action::Types::UpdateScope scope{};                ///< Surface and device-wide event policy for this processor.
            Action::Types::Seconds elapsed{};                  ///< Delta supplied to the most recent Action update, including carried capture-failure time.
        };

        /// @brief Outcome of one Manager update where Desktop pumping succeeded.
        struct UpdateResult
        {
            std::uint64_t desktopEventsDropped = 0;                       ///< Events dropped by the Desktop pump.
            bool inputCaptured = false;                                   ///< Whether this update captured a fresh Input frame.
            bool actionProcessorsUpdated = false;                         ///< Whether at least one managed processor consumed this frame.
            std::optional<GameWIP::Status::Types::Status> inputFailure{}; ///< Recoverable Input capture or descriptor failure.
        };
    } // namespace Types

    namespace Internal
    {
        struct ManagerState;
    }

    /// @brief Owns and coordinates an application's Desktop windows, shared Input session, and Action processors.
    /// @details One Manager thread owns all managed Desktop::Window objects and the shared Input system. Action callbacks run on their
    ///          processor's shared or dedicated worker. Manager operations are synchronous; calls from a Manager callback return ResourceBusy.
    ///          The Manager must outlive every callback context and must not be destroyed from one of its callbacks.
    class WINDOW_MANAGER_EXPORT Manager final
    {
    public:
        /// @brief Creates a Manager with default Input and Action settings.
        Manager() noexcept;

        /// @brief Creates a Manager with shared Input and Action worker settings.
        explicit Manager(Types::Settings settings) noexcept;

        Manager(const Manager &) = delete;
        Manager &operator=(const Manager &) = delete;
        Manager(Manager &&) = delete;
        Manager &operator=(Manager &&) = delete;

        /// @brief Closes managed windows and joins owned worker threads.
        ~Manager() noexcept;

        /// @brief Opens a Main or Auxiliary window with direct Desktop description and per-window subsystem choices.
        /// @param role Manager close and uniqueness policy.
        /// @param description Initial Desktop properties.
        /// @param action Optional Action map and profile; one processor is created when supplied.
        /// @param input Window-bound attachment policy. Automatic attaches Main and action-configured windows.
        /// @param close Native close-request policy.
        /// @return Window identity and any partial Input or Action startup failures.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::OpenResult> open(
            Types::WindowRole role,
            Desktop::Types::Description description = {},
            std::optional<Types::ActionSettings> action = std::nullopt,
            Types::InputAttachmentPolicy input = Types::InputAttachmentPolicy::Automatic,
            Types::ClosePolicy close = Types::ClosePolicy::RoleDefault) noexcept;

        /// @brief Opens the application's visible Main window and attaches it to shared Input.
        /// @param description Initial Desktop properties.
        /// @param action Optional Action map and profile; one processor is created when supplied.
        /// @param close Native close-request policy; RoleDefault closes the managed window group.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::OpenResult> openMain(
            Desktop::Types::Description description = {},
            std::optional<Types::ActionSettings> action = std::nullopt,
            Types::ClosePolicy close = Types::ClosePolicy::RoleDefault) noexcept;

        /// @brief Opens a non-focusable borderless fullscreen extension on a selected monitor.
        /// @details The extension has Auxiliary role, no native owner, and no Input or Action attachment. It mirrors Main minimize and restore
        ///          while remaining borderless fullscreen on its monitor.
        /// @param monitor Monitor whose bounds define the fullscreen window.
        /// @param description Additional Desktop properties; mode, owner, and activation settings are set by the preset.
        /// @param close Native close-request policy; RoleDefault closes only the extension.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::OpenResult> openExtension(
            Desktop::Types::Display::MonitorId monitor,
            Desktop::Types::Description description = {},
            Types::ClosePolicy close = Types::ClosePolicy::RoleDefault) noexcept;

        /// @brief Opens an Auxiliary tool window, attaches it to shared Input, and optionally creates its own Action processor.
        /// @param description Initial Desktop properties; Main is the native owner when no owner is supplied.
        /// @param action Optional Action map and profile; one processor is created when supplied.
        /// @param close Native close-request policy; RoleDefault closes only the Tool.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::OpenResult> openTool(
            Desktop::Types::Description description = {},
            std::optional<Types::ActionSettings> action = std::nullopt,
            Types::ClosePolicy close = Types::ClosePolicy::RoleDefault) noexcept;

        /// @brief Opens a visible, non-focusable Auxiliary display window with no Input or Action processor.
        /// @param description Initial Desktop properties; Main is the native owner when no owner is supplied.
        /// @param close Native close-request policy; RoleDefault closes only the Debug window.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::OpenResult> openDebug(
            Desktop::Types::Description description = {},
            Types::ClosePolicy close = Types::ClosePolicy::RoleDefault) noexcept;

        /// @brief Pumps Desktop once, captures Input, and synchronously updates managed Action processors.
        /// @details Frames remain ordered. Separate Dedicated processors update in parallel; the call waits for every processor before returning.
        ///          Input capture failures are reported in UpdateResult and do not update Action; elapsed time is carried to the next captured frame.
        /// @param elapsed Time since the previous update, used for Action gesture timers.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::UpdateResult> update(Action::Types::Seconds elapsed) noexcept;

        /// @brief Closes one Auxiliary window immediately, or closes every managed window when @p window is Main.
        /// @param window Managed window to close.
        [[nodiscard]] GameWIP::Status::Types::Result<void> close(Desktop::Types::WindowId window) noexcept;

        /// @brief Closes all managed windows and the shared Input session.
        [[nodiscard]] GameWIP::Status::Types::Result<void> closeAll() noexcept;

        /// @brief Queues a native close request for manager policy processing during the next update().
        /// @param window Managed window that should receive a close request.
        [[nodiscard]] GameWIP::Status::Types::Result<void> requestClose(Desktop::Types::WindowId window) noexcept;

        /// @brief Copies and clears native close requests reported since the previous call.
        /// @details Includes automatically handled RoleDefault requests, whose windows may already be closed, and Manual requests.
        /// @return Requests copied from the pending queue.
        [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Types::CloseRequest>> takeCloseRequests() noexcept;

        /// @brief Clears one Manual window's pending native close flag so a later request can be reported again.
        /// @param window Managed Manual-policy window.
        [[nodiscard]] GameWIP::Status::Types::Result<void> dismissCloseRequest(Desktop::Types::WindowId window) noexcept;

        /// @brief Includes or excludes unscoped device input in one managed Action processor.
        /// @param window Window whose Action processor policy changes.
        /// @param enabled Whether the processor accepts device-wide events.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setDeviceWideInput(Desktop::Types::WindowId window, bool enabled) noexcept;

        /// @brief Returns the Main window identity when one is open.
        [[nodiscard]] GameWIP::Status::Types::Result<std::optional<Desktop::Types::WindowId>> mainWindow() noexcept;

        /// @brief Returns the currently focused managed window identity, when any.
        [[nodiscard]] GameWIP::Status::Types::Result<std::optional<Desktop::Types::WindowId>> focusedWindow() noexcept;

        /// @brief Copies current managed-window identities and subsystem state.
        [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Types::WindowInfo>> windows() noexcept;

        /// @brief Reports whether at least one managed window is open.
        [[nodiscard]] GameWIP::Status::Types::Result<bool> isOpen() noexcept;

        /// @brief Copies backend availability and failure state from the shared Input session.
        [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Input::Types::BackendInfo>> inputBackends() noexcept;

        /// @brief Copies shared Input health counters.
        [[nodiscard]] GameWIP::Status::Types::Result<Input::Types::Health> inputHealth() noexcept;

        /// @brief Runs a callback on the Input owner thread with the latest captured frame and descriptors.
        /// @details The callback must not capture, close, or retain the Input system or context references beyond the callback, and must not call
        /// Manager APIs.
        /// @param callback Synchronous callback receiving borrowed Input state.
        template <typename Callback> [[nodiscard]] GameWIP::Status::Types::Result<void> withInput(Callback &&callback) noexcept
        {
            using CallbackType = std::remove_reference_t<Callback>;
            using ReturnType = std::invoke_result_t<CallbackType &, const Types::InputContext &>;
            static_assert(std::is_void_v<ReturnType>, "withInput callbacks return void; capture results by reference");
            void *context = const_cast<void *>(static_cast<const void *>(std::addressof(callback)));
            return withInputImpl(
                context,
                [](void *userData, const Types::InputContext &inputContext)
                {
                    (*static_cast<CallbackType *>(userData))(inputContext);
                });
        }

        /// @brief Runs a callback on the Desktop owner thread with a borrowed managed Window.
        /// @details The callback must not call Manager APIs or retain the Window reference beyond the callback.
        /// @param id Managed window to borrow.
        /// @param callback Synchronous callback receiving the borrowed window.
        template <typename Callback>
        [[nodiscard]] GameWIP::Status::Types::Result<void> withWindow(Desktop::Types::WindowId id, Callback &&callback) noexcept
        {
            using CallbackType = std::remove_reference_t<Callback>;
            using ReturnType = std::invoke_result_t<CallbackType &, Desktop::Window &>;
            static_assert(std::is_void_v<ReturnType>, "withWindow callbacks return void; capture results by reference");
            void *context = const_cast<void *>(static_cast<const void *>(std::addressof(callback)));
            return withWindowImpl(
                id,
                context,
                [](void *userData, Desktop::Window &window)
                {
                    (*static_cast<CallbackType *>(userData))(window);
                });
        }

        /// @brief Runs a callback on the Action worker that owns one managed processor.
        /// @details The callback must not call Manager APIs or retain the processor or Types::ActionContext references beyond the callback.
        ///          Processor-bound helpers, such as Action::BindingSession, must not outlive the callback.
        /// @param id Managed window whose Action processor is borrowed.
        /// @param callback Synchronous callback receiving the processor and its latest runtime context.
        template <typename Callback>
        [[nodiscard]] GameWIP::Status::Types::Result<void> withActionProcessor(Desktop::Types::WindowId id, Callback &&callback) noexcept
        {
            using CallbackType = std::remove_reference_t<Callback>;
            using ReturnType = std::invoke_result_t<CallbackType &, Action::Processor &, const Types::ActionContext &>;
            static_assert(std::is_void_v<ReturnType>, "withActionProcessor callbacks return void; capture results by reference");
            void *context = const_cast<void *>(static_cast<const void *>(std::addressof(callback)));
            return withActionProcessorImpl(
                id,
                context,
                [](void *userData, Action::Processor &processor, const Types::ActionContext &actionContext)
                {
                    (*static_cast<CallbackType *>(userData))(processor, actionContext);
                });
        }

    private:
        using WindowCallback = void (*)(void *, Desktop::Window &);
        using ActionCallback = void (*)(void *, Action::Processor &, const Types::ActionContext &);
        using InputCallback = void (*)(void *, const Types::InputContext &);

        [[nodiscard]] GameWIP::Status::Types::Result<void> withInputImpl(void *context, InputCallback callback) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> withWindowImpl(
            Desktop::Types::WindowId id,
            void *context,
            WindowCallback callback) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> withActionProcessorImpl(
            Desktop::Types::WindowId id,
            void *context,
            ActionCallback callback) noexcept;

        std::unique_ptr<Internal::ManagerState> state_{};
    };
} // namespace GameWIP::WindowManager
