/// @file window.h
/// @brief Portable top-level desktop-window API for GameWIP.

#pragma once

#include "status/result.h"
#include "desktop/window/description.h"
#include "desktop/display.h"
#include "desktop/window/events.h"
#include "desktop/window/icon_types.h"
#include "desktop/types.h"
#include "desktop/desktop_export.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace GameWIP::Desktop
{
    namespace Accessibility
    {
        class Facade;
    } // namespace Accessibility

    namespace Internal
    {
        struct AccessibilityState;
        struct AccessibilityStateDeleter
        {
            void operator()(AccessibilityState *state) const noexcept;
        };
        struct RendererIntegrationState;
        class PresentationPublicationState;
        struct WindowState;
        struct WindowAccess;
    } // namespace Internal

    namespace Types
    {
        /// @brief Cached state for a non-windowed mode.
        struct FullscreenState
        {
            std::optional<Display::MonitorId> monitor;         ///< Active fullscreen monitor, or nullopt when windowed/unavailable.
            std::optional<Display::Mode> requestedDisplayMode; ///< Physical mode requested by the caller, if any.
            std::optional<Display::Mode> activeDisplayMode;    ///< Physical mode currently active, including when no mode was requested.
            bool displayModeMatchedExactly = false;            ///< Whether requestedDisplayMode is active exactly.
            bool suspended = false;                            ///< Whether fullscreen is temporarily suspended.
        };

        /// @brief Call-scoped declarative custom-chrome hit-test layout.
        struct CustomChromeLayout
        {
            std::span<const LogicalRect> draggableRegions;   ///< Client-local draggable regions.
            std::optional<LogicalRect> systemMenuRegion;     ///< Optional system-menu region.
            std::optional<LogicalRect> minimizeButtonRegion; ///< Optional minimize-button region.
            std::optional<LogicalRect> maximizeButtonRegion; ///< Optional maximize-button region.
            std::optional<LogicalRect> closeButtonRegion;    ///< Optional close-button region.
        };

        /// @brief Call-scoped declarative pointer-region layout.
        struct PointerInputLayout
        {
            PointerInputMode mode = PointerInputMode::Normal; ///< Hit-test policy.
            std::span<const LogicalRect> regions;             ///< Client-local acceptance or rejection regions.
        };

        /// @brief Portable backend capability.
        enum class Capability : std::uint8_t
        {
            MultipleWindows,           ///< More than one Window may be open in the process.
            MultipleWindowThreads,     ///< Independent threads may own different Windows.
            OwnedWindows,              ///< Native owner/owned relationships are supported.
            RuntimeOwnerChange,        ///< An open Window's owner relationship may change.
            WindowPositioning,         ///< Programmatic desktop positioning is supported.
            ProgrammaticFocus,         ///< Focus and activation may be requested programmatically.
            AttentionRequest,          ///< Platform attention may be requested without focus.
            RuntimeDecorationChange,   ///< Decoration mode may change after open.
            CustomChrome,              ///< Declarative custom drag and caption-control regions are supported.
            WindowIcon,                ///< Runtime custom icon images are supported.
            AspectRatioConstraint,     ///< Native user resizing can enforce a client aspect ratio.
            RuntimeInteractionControl, ///< Native user interaction can be enabled or disabled at runtime.
            AlwaysOnTop,               ///< Topmost desktop ordering is supported.
            Opacity,                   ///< Whole-Window opacity is supported.
            TransparentFramebuffer,    ///< Framebuffer alpha can reach desktop composition.
            SystemBackdrop,            ///< Optional native backdrop effects are supported.
            PointerClickThrough,       ///< Whole-client pointer click-through is supported.
            PointerRegions,            ///< Declarative logical pointer regions are supported.
            PointerHitMask,            ///< Renderer-published pixel hit masks are supported.
            CursorConfinement,         ///< Cursor confinement to the client area is supported.
            RelativeCursor,            ///< Relative cursor mode is supported.
            CursorWarping,             ///< Programmatic client-local cursor positioning is supported.
            CustomCursor,              ///< Application-provided native cursor images are supported.
            FileDrop,                  ///< Portable file-drop events are supported.
            ExclusiveFullscreen,       ///< Exclusive display-mode fullscreen is supported.
            OcclusionReporting,        ///< Renderer occlusion-provider feedback is supported.
            ChildSurface,              ///< Managed native child-window hosts are supported.
            Accessibility,             ///< Optional semantic accessibility/UI Automation bridge is supported.
            Count                      ///< Enumerator count used to bound capability bit indexes.
        };

        static_assert(static_cast<std::size_t>(Capability::Count) <= 64, "Capabilities::flags holds at most 64 capabilities");

        /// @brief Backend capability flags and declarative-region limits.
        struct Capabilities
        {
            std::uint64_t flags = 0;                      ///< Bit set indexed by Capability.
            std::uint32_t maximumCustomChromeRegions = 0; ///< Maximum draggable custom-chrome regions.
            std::uint32_t maximumPointerInputRegions = 0; ///< Maximum pointer-input regions.

            /// @brief Reports whether the backend advertises @p capability.
            /// @return False for Capability::Count or any out-of-range value.
            [[nodiscard]] constexpr bool supports(Capability capability) const noexcept
            {
                const auto index = static_cast<std::uint8_t>(capability);
                return index < static_cast<std::uint8_t>(Capability::Count) && (flags & (std::uint64_t{1} << index)) != 0;
            }
        };
    } // namespace Types

    /// @brief Returns cached backend/environment capabilities.
    /// @return The query status and capability flags available in the current process environment.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Capabilities> getCapabilities() noexcept;
    /// @brief Reports whether the backend advertises the requested Window capability.
    [[nodiscard]] DESKTOP_EXPORT bool supports(Types::Capability capability) noexcept;

    /// @brief Non-copyable, non-movable RAII owner of one native top-level desktop Window.
    /// @details Except wakeEventWait(), operations require the opening thread by default. Cached
    /// getters do not query the backend and are unsynchronized until the documented presentation
    /// subset is opted into with Renderer::enableConcurrentPresentationReads(). Concurrent
    /// destruction is not safe; callers must stop renderer reads first.
    class DESKTOP_EXPORT Window final
    {
    public:
        /// @name Lifecycle
        /// @{

        /// @brief Constructs a closed Window owner.
        /// @details Does not allocate concurrent presentation-publication storage.
        Window() noexcept;
        Window(const Window &) = delete;
        Window &operator=(const Window &) = delete;
        Window(Window &&) = delete;
        Window &operator=(Window &&) = delete;

        /// @brief Closes the native lifetime and releases owned state.
        /// @details Renderer readers must already be stopped or joined before C++ object destruction.
        ~Window() noexcept;

        /// @brief Opens with Events::kDefaultQueueCapacity internal slots.
        /// @details Previously enabled concurrent presentation state remains at closed defaults until open commits successfully.
        /// @param description Initial Window properties and policies.
        /// @return Success, or a status explaining why no native Window was opened.
        [[nodiscard]] GameWIP::Status::Types::Result<void> open(const Types::Description &description = {}) noexcept;
        /// @brief Opens with an explicit event-queue ownership policy.
        /// @details Use Events::owned() for Window-owned storage or Events::borrowed() when the
        /// caller must retain and not move its storage through deferred finalization.
        /// @param description Initial Window properties and policies.
        /// @param queue Explicit queue storage and ownership policy.
        /// @return Success, or a status explaining why no native Window was opened.
        [[nodiscard]] GameWIP::Status::Types::Result<void> open(
            const Types::Description &description,
            Types::Events::QueueConfiguration queue) noexcept;

        /// @brief Reports whether native Window operations are available.
        [[nodiscard]] bool isOpen() const noexcept;
        /// @brief Returns the portable native-resource lifecycle state.
        /// @return The current lifecycle state, including pending owner-thread finalization.
        [[nodiscard]] Types::LifetimeState lifetimeState() const noexcept;
        /// @brief Closes the native lifetime on its owner thread.
        /// @details Resets enabled presentation publication to closed defaults without freeing or disabling its stable allocation.
        /// @return Success when closed or already closed; ResourceBusy on the wrong thread; otherwise the native cleanup failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> close() noexcept;
        /// @}

        /// @name Identity and ownership
        /// @{

        /// @brief Returns the identity retained for the current lifetime.
        /// @return The current identity, including during pending finalization, or an invalid ID while fully closed.
        [[nodiscard]] Types::WindowId id() const noexcept;
        /// @brief Returns the current owner Window identity.
        /// @return The owner identity, or std::nullopt when this Window has no owner.
        [[nodiscard]] std::optional<Types::WindowId> ownerId() const noexcept;
        /// @brief Reports whether the caller is the current open lifetime's owner thread.
        [[nodiscard]] bool ownedByCurrentThread() const noexcept;
        /// @brief Reports whether the backend advertises the requested Window capability.
        [[nodiscard]] bool supports(Types::Capability capability) const noexcept;
        /// @brief Returns a lightweight façade for this Window's optional accessibility bridge.
        /// @details The façade does not own the Window and is valid only while this Window object
        /// remains alive. Calling this accessor does not allocate or enable the bridge; enable()
        /// on the returned façade performs explicit per-open activation.
        [[nodiscard]] Accessibility::Facade accessibility() noexcept;
        /// @brief Changes or clears the native owner relationship.
        /// @param owner New owner identity, or std::nullopt to remove the relationship.
        /// @return Success, or the validation, ownership, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setOwner(std::optional<Types::WindowId> owner) noexcept;
        /// @}

        /// @name Close requests
        /// @{

        /// @brief Returns whether a close request is pending.
        /// @return True after a close request and before it is cleared or the Window closes.
        [[nodiscard]] bool hasCloseRequest() const noexcept;
        /// @brief Queues a programmatic close request without destroying the native Window.
        /// @return Success, or the open-state, thread, or native queueing failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> requestClose() noexcept;
        /// @brief Clears the cached close-request flag.
        /// @return Success, or the open-state or wrong-thread failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> clearCloseRequest() noexcept;
        /// @}

        /// @name Event queue
        /// @{

        /// @brief Removes the oldest queued event when available.
        /// @param outEvent Receives the removed event on success and is unchanged when the queue is empty.
        /// @return True when an event was removed; otherwise false.
        [[nodiscard]] bool popEvent(Types::Event &outEvent) noexcept;
        /// @brief Removes up to the destination size oldest queued events.
        /// @param destination Storage that receives events in queue order.
        /// @return The number of events copied and removed.
        [[nodiscard]] std::size_t popEvents(std::span<Types::Event> destination) noexcept;
        /// @brief Removes all queued events.
        void clearEvents() noexcept;
        /// @brief Returns cached event-queue capacity, queued count, and dropped-event count.
        [[nodiscard]] Types::Events::QueueInfo eventQueueInfo() const noexcept;
        /// @brief Resets the current lifetime's dropped-event counter.
        void clearDroppedEventCount() noexcept;
        /// @brief Wakes a thread blocked in Events::wait without queuing an event.
        /// @details May run on another thread while the open lifetime remains stable. Synchronize
        /// with open, close, native destruction, and C++ object destruction.
        /// @return Success, or the open-state or native wake failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> wakeEventWait() const noexcept;
        /// @}

        /// @name Cached state
        /// @{

        /// @brief Returns the cached UTF-8 title.
        /// @return A view valid until the title changes or the Window closes.
        [[nodiscard]] std::string_view title() const noexcept;
        /// @brief Returns the cached logical client extent.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        /// @return Client width and height in logical units.
        [[nodiscard]] Types::LogicalSize clientSize() const noexcept;
        /// @brief Returns the cached physical framebuffer extent.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        /// @return Framebuffer width and height in physical pixels.
        [[nodiscard]] Types::PixelSize framebufferSize() const noexcept;
        /// @brief Returns the cached virtual-screen client position.
        /// @return Client-origin position in physical virtual-screen coordinates.
        [[nodiscard]] Types::ScreenPosition clientPosition() const noexcept;
        /// @brief Returns the cached complete native frame rectangle.
        /// @return Outer frame rectangle in physical virtual-screen coordinates.
        [[nodiscard]] Types::ScreenRect frameRect() const noexcept;
        /// @brief Returns cached client-to-frame edge distances.
        /// @return Physical inset from each outer frame edge to the client area.
        [[nodiscard]] Types::Insets frameInsets() const noexcept;
        /// @brief Returns the cached logical-to-physical scale.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        /// @return Horizontal and vertical content scale.
        [[nodiscard]] Types::ContentScale contentScale() const noexcept;
        /// @brief Returns the cached effective content DPI.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        /// @return Horizontal and vertical effective DPI.
        [[nodiscard]] Types::Dpi effectiveDpi() const noexcept;
        /// @brief Returns the cached DPI resize policy.
        /// @return The policy applied when the effective DPI changes.
        [[nodiscard]] Types::DpiResizePolicy dpiResizePolicy() const noexcept;
        /// @brief Returns the cached current monitor identity.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        /// @return Current monitor ID, or an invalid ID when no monitor is known.
        [[nodiscard]] Types::Display::MonitorId currentMonitor() const noexcept;
        /// @brief Returns the cached top-level mode.
        /// @return Current windowed, borderless-fullscreen, or exclusive-fullscreen mode.
        [[nodiscard]] Types::WindowMode windowMode() const noexcept;
        /// @brief Returns cached fullscreen state.
        /// @return Active monitor, requested physical mode, active physical mode, and suspension state.
        [[nodiscard]] Types::FullscreenState fullscreenState() const noexcept;
        /// @brief Returns the cached presentation state.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        /// @return Current normal, minimized, or maximized presentation state.
        [[nodiscard]] Types::PresentationState presentationState() const noexcept;
        /// @brief Returns the cached decoration policy.
        /// @return Current system or custom decoration mode.
        [[nodiscard]] Types::DecorationMode decorationMode() const noexcept;
        /// @brief Returns cached standard-control availability.
        /// @return Current minimize, maximize, and close-control policy.
        [[nodiscard]] Types::Controls controls() const noexcept;
        /// @brief Returns cached logical client-size limits.
        /// @return Current minimum and maximum logical client-size constraints.
        [[nodiscard]] Types::SizeLimits sizeLimits() const noexcept;
        /// @brief Returns the cached optional client aspect-ratio constraint.
        /// @return The active ratio, or std::nullopt when unconstrained.
        [[nodiscard]] std::optional<Types::AspectRatio> aspectRatio() const noexcept;
        /// @brief Returns the cached cursor mode.
        /// @return Current cursor visibility, confinement, or relative-input mode.
        [[nodiscard]] Types::CursorMode cursorMode() const noexcept;
        /// @brief Returns the cached cursor shape.
        /// @return Current standard system cursor shape.
        [[nodiscard]] Types::CursorShape cursorShape() const noexcept;
        /// @brief Returns the cached pointer hit-test policy.
        /// @return Current whole-client, declarative-region, or renderer-mask policy.
        [[nodiscard]] Types::PointerInputMode pointerInputMode() const noexcept;
        /// @brief Returns the cached pointer-input region count.
        /// @return Number of copied declarative pointer-input regions.
        [[nodiscard]] std::size_t pointerInputRegionCount() const noexcept;
        /// @brief Returns the cached backdrop treatment.
        /// @return Current optional platform backdrop effect.
        [[nodiscard]] Types::BackdropEffect backdropEffect() const noexcept;
        /// @brief Returns the cached opacity in [0, 1].
        /// @return Current whole-Window opacity.
        [[nodiscard]] float opacity() const noexcept;
        /// @brief Reports whether the cached Window state requests visibility.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        [[nodiscard]] bool visible() const noexcept;
        /// @brief Reports whether the Window has keyboard focus.
        [[nodiscard]] bool focused() const noexcept;
        /// @brief Reports whether an OS-managed interactive move or resize is active.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        [[nodiscard]] bool interactiveMoveResizeActive() const noexcept;
        /// @brief Reports whether the cached presentation state is minimized.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        [[nodiscard]] bool minimized() const noexcept;
        /// @brief Reports whether the cached presentation state is maximized.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        [[nodiscard]] bool maximized() const noexcept;
        /// @brief Returns renderer-supplied occlusion state when a provider is attached.
        /// @details Owner-thread-only until Renderer::enableConcurrentPresentationReads() succeeds; then safe for concurrent reads.
        /// @return The last attached renderer report, or false without a provider.
        [[nodiscard]] bool occluded() const noexcept;
        /// @brief Reports whether the cursor is cached inside the client area.
        [[nodiscard]] bool cursorInside() const noexcept;
        /// @brief Reports whether user-driven resizing is enabled.
        [[nodiscard]] bool resizable() const noexcept;
        /// @brief Reports whether the Window is eligible for keyboard focus.
        [[nodiscard]] bool focusable() const noexcept;
        /// @brief Reports whether native user interaction is enabled.
        [[nodiscard]] bool userInteractionEnabled() const noexcept;
        /// @brief Reports whether topmost ordering is requested.
        [[nodiscard]] bool alwaysOnTop() const noexcept;
        /// @brief Reports whether portable file-drop events are enabled.
        [[nodiscard]] bool fileDropEnabled() const noexcept;
        /// @brief Reports whether transparent framebuffer composition is enabled.
        [[nodiscard]] bool transparentFramebuffer() const noexcept;
        /// @}

        /// @name Geometry and content
        /// @{

        /// @brief Replaces the UTF-8 native and cached title.
        /// @param utf8Title Complete valid UTF-8 without embedded U+0000.
        /// @return Success, or the validation, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setTitle(std::string_view utf8Title) noexcept;
        /// @brief Replaces platform icon images from call-scoped RGBA8 views.
        /// @param images Non-empty icon views copied before return.
        /// @return Success, or the validation, open-state, thread, allocation, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setIcon(std::span<const Types::IconImageView> images) noexcept;
        /// @brief Restores the platform-default Window icon.
        /// @return Success, or the open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> clearIcon() noexcept;
        /// @brief Changes the logical client extent.
        /// @param size Requested nonzero client size in logical units.
        /// @return Success, or the validation, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setClientSize(Types::LogicalSize size) noexcept;
        /// @brief Changes the virtual-screen client position.
        /// @param position Requested client origin in physical virtual-screen coordinates.
        /// @return Success, or the open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setClientPosition(Types::ScreenPosition position) noexcept;
        /// @brief Changes the virtual-screen client position and logical extent together.
        /// @param position Requested client origin in physical virtual-screen coordinates.
        /// @param size Requested nonzero client size in logical units.
        /// @return Success, or the validation, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setClientRect(Types::ScreenPosition position, Types::LogicalSize size) noexcept;
        /// @brief Centers the Window on a requested or current monitor.
        /// @param monitor Target monitor, or std::nullopt to use the current/nearest monitor.
        /// @return Success, ResourceBusy while not windowed, or the monitor, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> centerOn(std::optional<Types::Display::MonitorId> monitor = std::nullopt) noexcept;
        /// @brief Replaces logical client-size constraints.
        /// @param limits Minimum and optional maximum client size in logical units.
        /// @return Success, or the validation, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setSizeLimits(const Types::SizeLimits &limits) noexcept;
        /// @brief Replaces or clears the logical client aspect-ratio constraint.
        /// @param aspectRatio Positive ratio to enforce, or std::nullopt to clear it.
        /// @return Success, or the validation, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setAspectRatio(std::optional<Types::AspectRatio> aspectRatio) noexcept;
        /// @brief Converts a client-local logical position to virtual-screen pixels.
        /// @param position Position relative to the logical client origin.
        /// @return Status and converted physical virtual-screen position.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::ScreenPosition> clientToScreen(Types::LogicalPosition position) const noexcept;
        /// @brief Converts a virtual-screen pixel position to client-local logical units.
        /// @param position Position in physical virtual-screen coordinates.
        /// @return Status and converted logical client position.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::LogicalPosition> screenToClient(Types::ScreenPosition position) const noexcept;
        /// @brief Changes how logical and physical client size respond to DPI transitions.
        /// @param policy Logical-size or physical-pixel preservation policy.
        /// @return Success, or the validation, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setDpiResizePolicy(Types::DpiResizePolicy policy) noexcept;
        /// @}

        /// @name Presentation and interaction
        /// @{

        /// @brief Shows the native Window.
        /// @return Success, or the open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> show() noexcept;
        /// @brief Hides the native Window.
        /// @return Success, or the open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> hide() noexcept;
        /// @brief Requests keyboard focus and activation.
        /// @return Success when the request was submitted, or the open-state, thread, policy, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> requestFocus() noexcept;
        /// @brief Requests platform attention without requiring focus.
        /// @return Success when the request was submitted, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> requestAttention() noexcept;
        /// @brief Requests minimized presentation.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> minimize() noexcept;
        /// @brief Requests maximized presentation.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> maximize() noexcept;
        /// @brief Restores normal presentation.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> restore() noexcept;
        /// @brief Applies a validated top-level and optional exclusive display-mode request.
        /// @param request Use WindowModes::windowed(), borderlessFullscreen(), or exclusiveFullscreen().
        /// @return Success, or the validation, monitor, capability, open-state, thread, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setWindowMode(const Types::WindowModeRequest &request) noexcept;
        /// @brief Enables or disables user resizing.
        /// @details Disable the maximize control with setControls() before disabling resizing.
        /// @param resizable Whether the user may resize the Window.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setResizable(bool resizable) noexcept;
        /// @brief Changes the non-client decoration policy.
        /// @param mode System or custom decoration mode.
        /// @return Success, or the validation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setDecorationMode(Types::DecorationMode mode) noexcept;
        /// @brief Replaces standard system-control availability.
        /// @details A maximize control requires resizable() to be true.
        /// @param controls Requested minimize, maximize, and close-control policy.
        /// @return Success, or the validation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setControls(const Types::Controls &controls) noexcept;
        /// @brief Enables or disables keyboard focus eligibility.
        /// @param focusable Whether the Window may receive keyboard focus.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setFocusable(bool focusable) noexcept;
        /// @brief Enables or disables user interaction.
        /// @param enabled Whether native user interaction is enabled.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setUserInteractionEnabled(bool enabled) noexcept;
        /// @brief Enables or disables topmost ordering.
        /// @param alwaysOnTop Whether to request topmost ordering.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setAlwaysOnTop(bool alwaysOnTop) noexcept;
        /// @brief Changes opacity in [0, 1].
        /// @param opacity Fully transparent 0 through fully opaque 1.
        /// @return Success, or the validation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setOpacity(float opacity) noexcept;
        /// @brief Changes the optional platform backdrop treatment.
        /// @param effect Requested backdrop effect, including None.
        /// @return Success, or the validation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setBackdropEffect(Types::BackdropEffect effect) noexcept;
        /// @brief Enables or disables portable file-drop events.
        /// @param enabled Whether accepted native drops become portable events.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setFileDropEnabled(bool enabled) noexcept;
        /// @brief Copies a declarative custom-chrome layout into Window-owned state.
        /// @param layout Drag and caption-control regions in logical client coordinates.
        /// @return Success, or the validation, allocation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setCustomChromeLayout(const Types::CustomChromeLayout &layout) noexcept;
        /// @brief Clears all custom-chrome regions while retaining custom decoration mode.
        /// @return Success, or the open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> clearCustomChromeLayout() noexcept;
        /// @brief Copies a declarative pointer-input layout into Window-owned state.
        /// @param layout Pointer policy and logical client regions to copy.
        /// @return Success, or the validation, allocation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setPointerInputLayout(const Types::PointerInputLayout &layout) noexcept;
        /// @}

        /// @name Cursor controls
        /// @{

        /// @brief Changes cursor visibility, confinement, or relative behavior.
        /// @param mode Requested cursor mode.
        /// @return Success, or the validation, open-state, focus, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setCursorMode(Types::CursorMode mode) noexcept;
        /// @brief Changes the standard system cursor shape.
        /// @param shape Requested standard cursor shape.
        /// @return Success, or the validation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setCursorShape(Types::CursorShape shape) noexcept;
        /// @brief Warps the cursor to a client-local logical position.
        /// @param clientPosition Destination in logical client coordinates.
        /// @return Success, or the validation, open-state, thread, capability, or native failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setCursorPosition(Types::LogicalPosition clientPosition) noexcept;
        /// @brief Queries the current cursor position in client-local logical units.
        /// @return Status and current logical client position.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::LogicalPosition> cursorPosition() const noexcept;
        /// @}

    private:
        friend struct Internal::WindowAccess;
        std::unique_ptr<Internal::PresentationPublicationState> presentationPublication_; ///< Lazy, one-way concurrent-read state.
        std::unique_ptr<Internal::WindowState> state_;
        std::unique_ptr<Internal::RendererIntegrationState> rendererIntegration_;
        std::unique_ptr<Internal::AccessibilityState, Internal::AccessibilityStateDeleter>
            accessibilityState_; ///< Lazy state retained across open lifetimes.
    };
} // namespace GameWIP::Desktop
