/// @file action.h
/// @brief Public map, profile, and frame-evaluation interface for GameWIP Action.

#pragma once

#include "action/types.h"
#include "input/frame.h"
#include "input/standard.h"
#include "status/result.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#if defined(__has_include)
#if __has_include("action/action_export.h")
#include "action/action_export.h"
#endif
#endif
#ifndef ACTION_EXPORT
#define ACTION_EXPORT
#endif

namespace GameWIP::Action
{
    /// @brief Standard control identifiers available to Action bindings.
    namespace Standard = GameWIP::Input::Standard;

    namespace Internal
    {
        struct MapState;
        struct ProfileState;
        struct ProcessorState;
        struct BindingCaptureState;
        struct BindingSessionState;
    } // namespace Internal

    class Profile;
    class Processor;
    class BindingCapture;

    // ------------------------------------------------------------
    // Binding definition
    // ------------------------------------------------------------

    /// @brief Fluent builder for one editable profile binding.
    /// @details Externally synchronized with its Profile. Calls on the builder and access to its Profile must not overlap across threads.
    class ACTION_EXPORT BindingBuilder final
    {
    public:
        /// @brief Transfers a pending binding definition from another builder.
        BindingBuilder(BindingBuilder &&) noexcept;
        /// @brief Replaces this pending definition with another builder's.
        BindingBuilder &operator=(BindingBuilder &&) noexcept;
        BindingBuilder(const BindingBuilder &) = delete;
        BindingBuilder &operator=(const BindingBuilder &) = delete;
        ~BindingBuilder();

        /// @brief Binds a chord to a gesture.
        /// @details The control span must remain valid until commit() copies it into the profile. Every selector can match on any eligible
        ///          logical Input device, and one binding has one global gesture state. AnyOrder is the default; ListedOrder follows controls.
        BindingBuilder &chord(
            std::span<const Types::Binding::ControlSelector> controls,
            Types::Binding::Gesture gesture = Types::Binding::Press{},
            Types::Binding::ChordOrderPolicy orderPolicy = Types::Binding::ChordOrderPolicy::AnyOrder);

        /// @brief Binds an absolute numeric control threshold to a gesture.
        BindingBuilder &threshold(
            Types::Binding::ControlSelector control,
            Types::Binding::AxisThreshold threshold,
            Types::Binding::Gesture gesture = Types::Binding::Press{});

        /// @brief Maps one reported numeric component into an action value.
        BindingBuilder &value(
            Types::Binding::ControlSelector control,
            std::uint8_t sourceComponent = 0,
            Types::ActionComponent target = Types::ActionComponent::Scalar,
            Types::Binding::ValueSettings settings = {});

        /// @brief Binds committed text accepted by the processor's runtime update scope.
        BindingBuilder &text();

        /// @brief Validates and adds the binding to its profile.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::Id> commit();

    private:
        friend class Profile;

        struct ChordView
        {
            std::span<const Types::Binding::ControlSelector> controls{};
            Types::Binding::Gesture gesture = Types::Binding::Press{};
            Types::Binding::ChordOrderPolicy orderPolicy = Types::Binding::ChordOrderPolicy::AnyOrder;
        };

        using SourceDefinition = std::variant<std::monostate, ChordView, Types::Binding::Threshold, Types::Binding::Value, Types::Binding::Text>;

        BindingBuilder(Profile &profile, std::string_view actionKey);

        Profile *profile_ = nullptr;
        Types::ActionId action_{};
        SourceDefinition source_{};
        bool committed_ = false;
    };

    // ------------------------------------------------------------
    // Editable bindings
    // ------------------------------------------------------------

    /// @brief Editable binding data associated with one immutable map.
    /// @details Externally synchronized; concurrent reads and edits require caller-provided synchronization.
    class ACTION_EXPORT Profile final
    {
    public:
        Profile() noexcept;

        /// @brief Copies the editable binding data and IDs.
        Profile(const Profile &other);

        /// @brief Replaces editable binding data with a copy.
        Profile &operator=(const Profile &other);

        /// @brief Transfers editable binding data from another profile.
        Profile(Profile &&) noexcept;

        /// @brief Replaces this profile with another profile's data.
        Profile &operator=(Profile &&) noexcept;
        ~Profile();

        /// @brief Borrows the profile's ordered bindings.
        [[nodiscard]] std::span<const Types::Binding::Info> bindings() const noexcept;

        /// @brief Copies portable profile data without runtime binding IDs.
        [[nodiscard]] GameWIP::Status::Types::Result<ProfileData> data() const;

        /// @brief Finds the profile-local binding IDs for an action key.
        /// @return A successful empty list when the action has no bindings; NotOpen for an invalid profile.
        [[nodiscard]] GameWIP::Status::Types::Result<std::vector<Types::Binding::Id>> findBindingsForAction(std::string_view actionKey) const;

        /// @brief Adds a validated binding and returns its profile-local ID.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::Id> addBinding(Types::Binding::Definition binding);

        /// @brief Replaces a binding while retaining its ID.
        [[nodiscard]] GameWIP::Status::Types::Result<void> replaceBinding(Types::Binding::Id id, Types::Binding::Definition binding);

        /// @brief Removes a binding by its profile-local ID.
        [[nodiscard]] GameWIP::Status::Types::Result<void> removeBinding(Types::Binding::Id id) noexcept;

        /// @brief Enables or disables a binding without removing its definition.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setBindingEnabled(Types::Binding::Id id, bool enabled) noexcept;

        /// @brief Removes all profile bindings.
        void clearBindings() noexcept;

        /// @brief Starts a fluent binding definition for an action.
        /// @details The binding inherits the contexts declared by its action.
        /// @details The profile must outlive the returned builder. The action key is resolved when the builder is created.
        [[nodiscard]] BindingBuilder bind(std::string_view actionKey);

        /// @brief Returns whether this profile owns valid state.
        [[nodiscard]] bool isValid() const noexcept
        {
            return state_ != nullptr;
        }

    private:
        friend class BindingBuilder;
        friend class Map;
        friend class Processor;

        explicit Profile(std::unique_ptr<Internal::ProfileState> state) noexcept;

        std::unique_ptr<Internal::ProfileState> state_{};
    };

    // ------------------------------------------------------------
    // Immutable action map
    // ------------------------------------------------------------

    /// @brief Immutable actions, contexts, callbacks, and authored bindings.
    class ACTION_EXPORT Map final
    {
    public:
        Map() noexcept = default;

        /// @brief Shares the immutable map definition.
        Map(const Map &) noexcept = default;

        /// @brief Shares the immutable map definition.
        Map &operator=(const Map &) noexcept = default;

        /// @brief Transfers ownership of the immutable map reference.
        Map(Map &&) noexcept = default;

        /// @brief Replaces this map reference with another.
        Map &operator=(Map &&) noexcept = default;
        ~Map() = default;

        /// @brief Validates and stores a complete map definition.
        [[nodiscard]] static GameWIP::Status::Types::Result<Map> create(MapDefinition definition);

        /// @brief Returns the stored definition, or an empty definition when this map is invalid.
        [[nodiscard]] const MapDefinition &definition() const noexcept;

        /// @brief Finds an action by its stable key.
        [[nodiscard]] std::optional<Types::ActionId> findAction(std::string_view key) const noexcept;

        /// @brief Finds a context by its stable key.
        [[nodiscard]] std::optional<Types::ContextId> findContext(std::string_view key) const noexcept;

        /// @brief Creates an editable profile seeded with the map's authored bindings.
        [[nodiscard]] GameWIP::Status::Types::Result<Profile> makeDefaultProfile() const;

        /// @brief Creates a profile from externally loaded binding definitions.
        [[nodiscard]] GameWIP::Status::Types::Result<Profile> makeProfile(std::span<const Types::Binding::Definition> bindings) const;

        /// @brief Creates a profile from portable data and assigns fresh runtime binding IDs.
        [[nodiscard]] GameWIP::Status::Types::Result<Profile> makeProfile(const ProfileData &data) const;

        /// @brief Returns whether this Map owns a valid definition.
        [[nodiscard]] bool isValid() const noexcept
        {
            return state_ != nullptr;
        }

    private:
        friend class Profile;
        friend class Processor;

        explicit Map(std::shared_ptr<const Internal::MapState> state) noexcept
            : state_(std::move(state))
        {
        }

        std::shared_ptr<const Internal::MapState> state_{};
    };

    // ------------------------------------------------------------
    // Runtime evaluation
    // ------------------------------------------------------------

    /// @brief Evaluates one map and profile against caller-captured Input frames.
    /// @details The Processor does not own or capture Input. Callbacks run synchronously during update and context changes. They may change context
    ///          activation, but must not recursively update, recursively change contexts, or apply a profile during an update or context change.
    ///          Calls from separate threads must be externally serialized. Callbacks run on the calling thread and must not throw.
    class ACTION_EXPORT Processor final
    {
    public:
        Processor() noexcept;
        Processor(const Processor &) = delete;
        Processor &operator=(const Processor &) = delete;

        /// @brief Transfers runtime state from another Processor.
        Processor(Processor &&) noexcept;

        /// @brief Replaces runtime state with another Processor's.
        Processor &operator=(Processor &&) noexcept;
        ~Processor();

        /// @brief Creates an evaluator for a map and one of its profiles.
        [[nodiscard]] static GameWIP::Status::Types::Result<Processor> create(const Map &map, Profile profile);

        /// @brief Processes the logical Input events in one captured frame.
        /// @param frame Default Input event frame; optional source-state capture is not required.
        /// @param devices Current full descriptors from Input::System::devices().
        /// @param elapsed Time since the previous update, used for gesture timers.
        [[nodiscard]] GameWIP::Status::Types::Result<void> update(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed);

        /// @brief Processes one captured frame within a runtime surface scope.
        [[nodiscard]] GameWIP::Status::Types::Result<void> update(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed,
            Types::UpdateScope scope);

        /// @brief Changes a context's active state without synthesizing presses for held controls.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setContextActive(Types::ContextId context, bool active);

        /// @brief Activates or deactivates the context marked for binding capture in the Map.
        /// @details The Map may mark at most one inactive-by-default Exclusive context for this purpose.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setBindingCaptureActive(bool active);

        /// @brief Adds a known binding and applies the requested action edit policy.
        /// @details Replace removes prior bindings for the action. Add keeps them.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::EditResult> bind(
            Types::Binding::Definition definition,
            Types::Binding::EditMode mode = Types::Binding::EditMode::Replace);

        /// @brief Returns the latest state for an action.
        [[nodiscard]] const Types::ActionState *state(Types::ActionId action) const noexcept;

        /// @brief Returns the current resolution state for one profile binding.
        [[nodiscard]] Types::Binding::Status bindingStatus(Types::Binding::Id binding) const noexcept;

        /// @brief Returns the aggregate live state for one profile binding.
        /// @return Binding status and activity counts, or NotOpen or NotFound.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::RuntimeState> bindingState(Types::Binding::Id binding) const noexcept;

        /// @brief Reports whether an active Text binding needs Input text events.
        [[nodiscard]] bool wantsTextInput() const noexcept;

        /// @brief Replaces the profile and resets state only for bindings whose definitions changed.
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyProfile(Profile profile);

        /// @brief Borrows the currently applied editable profile.
        [[nodiscard]] const Profile &profile() const noexcept;

    private:
        friend class BindingCapture;

        explicit Processor(std::unique_ptr<Internal::ProcessorState> state) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<void> updateImpl(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed,
            std::optional<Types::UpdateScope> scope);

        std::unique_ptr<Internal::ProcessorState> state_{};
    };

    // ------------------------------------------------------------
    // Binding capture
    // ------------------------------------------------------------

    /// @brief Captures discrete controls in press order or a numeric component without editing a profile.
    /// @details Externally synchronized; calls on one capture instance must not overlap across threads.
    class ACTION_EXPORT BindingCapture final
    {
    public:
        BindingCapture() noexcept;
        BindingCapture(const BindingCapture &) = delete;
        BindingCapture &operator=(const BindingCapture &) = delete;

        /// @brief Transfers capture state from another operation.
        BindingCapture(BindingCapture &&) noexcept;

        /// @brief Replaces this operation with another capture state.
        BindingCapture &operator=(BindingCapture &&) noexcept;
        ~BindingCapture();

        /// @brief Starts capture after the last event in the supplied baseline frame.
        [[nodiscard]] static GameWIP::Status::Types::Result<BindingCapture> create(
            const Input::Types::Frame &baseline,
            Types::Binding::CaptureOptions options = {});

        /// @brief Starts capture after the last event accepted by @p scope.
        [[nodiscard]] static GameWIP::Status::Types::Result<BindingCapture> create(
            const Input::Types::Frame &baseline,
            Types::UpdateScope scope,
            Types::Binding::CaptureOptions options = {});

        /// @brief Updates capture from one default Input event frame.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::CaptureState> update(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed);

        /// @brief Advances capture using only events accepted by @p scope.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::CaptureState> update(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed,
            Types::UpdateScope scope);

        /// @brief Stops capture without producing a binding.
        void cancel() noexcept;

        /// @brief Returns captured controls after completion.
        [[nodiscard]] const Types::Binding::Captured *result() const noexcept;

        /// @brief Returns the current capture phase.
        [[nodiscard]] Types::Binding::CaptureState state() const noexcept;

        /// @brief Checks whether the captured chord satisfies every expected selector.
        /// @details Each expected selector must match a distinct captured control. The method does not complete the capture and returns false
        ///          after cancellation, interruption, a control limit, or timeout.
        [[nodiscard]] bool isChordComplete(std::span<const Types::Binding::ControlSelector> expected) const noexcept;

    private:
        explicit BindingCapture(std::unique_ptr<Internal::BindingCaptureState> state) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::CaptureState> updateImpl(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed,
            std::optional<Types::UpdateScope> scope);

        std::unique_ptr<Internal::BindingCaptureState> state_{};
    };

    // ------------------------------------------------------------
    // Capture and bind workflow
    // ------------------------------------------------------------

    /// @brief Captures a control for one binding and optionally applies it to a Processor.
    /// @details Externally synchronized with the referenced Processor. Calls through the session and Processor must be serialized, and the Processor
    ///          must outlive the session. Capture keeps the Map's marked binding-capture context active until binding or cancellation.
    class ACTION_EXPORT BindingSession final
    {
    public:
        BindingSession() noexcept;
        BindingSession(const BindingSession &) = delete;
        BindingSession &operator=(const BindingSession &) = delete;

        /// @brief Transfers the capture and profile-edit state from another session.
        BindingSession(BindingSession &&) noexcept;
        /// @brief Cancels the current session and takes another session's state.
        /// @details Cleanup is best-effort; call cancel() first when its result must be inspected.
        BindingSession &operator=(BindingSession &&) noexcept;
        /// @brief Releases the capture context if the session is still active.
        /// @details Cleanup is best-effort; call cancel() first when its result must be inspected.
        ~BindingSession();

        /// @brief Starts a filtered capture whose result can be bound or inspected later.
        [[nodiscard]] static GameWIP::Status::Types::Result<BindingSession> createCaptureOnly(
            Processor &processor,
            const Input::Types::Frame &baseline,
            std::string_view actionKey,
            Types::Binding::CaptureOptions options = {});

        /// @brief Starts a filtered capture whose result can be bound or inspected later.
        [[nodiscard]] static GameWIP::Status::Types::Result<BindingSession> createCaptureOnly(
            Processor &processor,
            const Input::Types::Frame &baseline,
            std::string_view actionKey,
            Types::UpdateScope scope,
            Types::Binding::CaptureOptions options = {});

        /// @brief Starts a filtered capture and applies the supplied binding recipe when it completes.
        /// @details The recipe's action key and source behavior are retained; its control selectors and captured component are filled from the
        /// result.
        [[nodiscard]] static GameWIP::Status::Types::Result<BindingSession> createAndBind(
            Processor &processor,
            const Input::Types::Frame &baseline,
            Types::Binding::Definition recipe,
            Types::Binding::CaptureOptions options = {},
            Types::Binding::EditMode mode = Types::Binding::EditMode::Replace);

        /// @brief Starts a filtered capture and applies a binding recipe when it completes.
        [[nodiscard]] static GameWIP::Status::Types::Result<BindingSession> createAndBind(
            Processor &processor,
            const Input::Types::Frame &baseline,
            Types::Binding::Definition recipe,
            Types::UpdateScope scope,
            Types::Binding::CaptureOptions options = {},
            Types::Binding::EditMode mode = Types::Binding::EditMode::Replace);

        /// @brief Advances capture using one default Input frame.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::CaptureState> update(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed);

        /// @brief Advances capture using only events accepted by @p scope.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::CaptureState> update(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed,
            Types::UpdateScope scope);

        /// @brief Binds a completed capture using the supplied source behavior and edit policy.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::EditResult> bindCaptured(
            Types::Binding::Source source,
            Types::Binding::EditMode mode = Types::Binding::EditMode::Replace);

        /// @brief Cancels capture and releases the marked context.
        [[nodiscard]] GameWIP::Status::Types::Result<void> cancel() noexcept;

        /// @brief Returns the captured input once the capture completes.
        [[nodiscard]] const Types::Binding::Captured *captured() const noexcept;

        /// @brief Returns the capture's current phase.
        [[nodiscard]] Types::Binding::CaptureState state() const noexcept;

        /// @brief Takes the profile edit produced by automatic or explicit binding.
        [[nodiscard]] std::optional<Types::Binding::EditResult> takeEdit() noexcept;

    private:
        explicit BindingSession(std::unique_ptr<Internal::BindingSessionState> state) noexcept;
        [[nodiscard]] GameWIP::Status::Types::Result<Types::Binding::CaptureState> updateImpl(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed,
            std::optional<Types::UpdateScope> scope);

        std::unique_ptr<Internal::BindingSessionState> state_{};
    };

    /// @brief Formats selectors as a compact, English control label for menus and diagnostics.
    /// @details Labels include available identity and selector filters. Standard controls use common names; generic and HID controls use stable
    ///          identifiers. Applications can localize the result as needed.
    [[nodiscard]] ACTION_EXPORT std::string controlsToString(std::span<const Types::Binding::ControlSelector> controls);
} // namespace GameWIP::Action
