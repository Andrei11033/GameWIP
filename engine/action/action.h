/// @file action.h
/// @brief Public map, profile, and frame-evaluation interface for GameWIP Action.

#pragma once

#include "action/types.h"
#include "input/frame.h"

#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>

#if defined(__has_include)
#if __has_include("action/action_export.h")
#include "action/action_export.h"
#endif
#endif
#ifndef ACTION_EXPORT
#define ACTION_EXPORT
#endif

namespace GameWIP::Status::Types
{
    template <typename T> class Result;
}

namespace GameWIP::Action
{
    namespace Internal
    {
        struct MapState;
        struct ProfileState;
        struct ProcessorState;
        struct BindingCaptureState;
    } // namespace Internal

    class Profile;
    class Processor;
    class BindingCapture;

    // ------------------------------------------------------------
    // Binding definition
    // ------------------------------------------------------------

    /// @brief Fluent builder for one editable profile binding.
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

        /// @brief Binds an unordered chord to a gesture.
        /// @details The control span must remain valid until commit() copies it into the profile.
        BindingBuilder &chord(std::span<const Types::ControlSelector> controls, Types::Gesture gesture = Types::Press{});

        /// @brief Binds an absolute numeric control threshold to a gesture.
        BindingBuilder &threshold(Types::ControlSelector control, Types::AxisThreshold threshold, Types::Gesture gesture = Types::Press{});

        /// @brief Maps one reported numeric component into an action value.
        BindingBuilder &value(
            Types::ControlSelector control,
            std::uint8_t sourceComponent = 0,
            Types::ActionComponent target = Types::ActionComponent::Scalar,
            Types::ValueSettings settings = {});

        /// @brief Binds committed text, optionally from one text surface.
        BindingBuilder &text(std::optional<Input::Types::SurfaceId> surface = std::nullopt);

        /// @brief Validates and adds the binding to its profile.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::BindingId> commit();

    private:
        friend class Profile;

        struct ChordView
        {
            std::span<const Types::ControlSelector> controls{};
            Types::Gesture gesture = Types::Press{};
        };

        using SourceDefinition = std::variant<std::monostate, ChordView, Types::ThresholdBinding, Types::ValueBinding, Types::TextBinding>;

        BindingBuilder(Profile &profile, std::string_view actionKey, std::string_view contextKey);

        Profile *profile_ = nullptr;
        Types::ActionId action_{};
        Types::ContextId context_{};
        SourceDefinition source_{};
        bool committed_ = false;
    };

    // ------------------------------------------------------------
    // Editable bindings
    // ------------------------------------------------------------

    /// @brief Editable binding data associated with one immutable map.
    class ACTION_EXPORT Profile final
    {
    public:
        Profile() noexcept = default;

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
        [[nodiscard]] std::span<const Types::BindingInfo> bindings() const noexcept;

        /// @brief Adds a validated binding and returns its profile-local ID.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::BindingId> addBinding(Types::BindingDefinition binding);

        /// @brief Replaces a binding while retaining its ID.
        [[nodiscard]] GameWIP::Status::Types::Result<void> replaceBinding(Types::BindingId id, Types::BindingDefinition binding);

        /// @brief Removes a binding by its profile-local ID.
        [[nodiscard]] GameWIP::Status::Types::Result<void> removeBinding(Types::BindingId id) noexcept;

        /// @brief Enables or disables a binding without removing its definition.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setBindingEnabled(Types::BindingId id, bool enabled) noexcept;

        /// @brief Removes all profile bindings.
        void clearBindings() noexcept;

        /// @brief Starts a fluent binding definition.
        /// @details The profile must outlive the returned builder. Action and context keys are resolved when the builder is created.
        [[nodiscard]] BindingBuilder bind(std::string_view actionKey, std::string_view contextKey);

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

    /// @brief Immutable actions, contexts, callbacks, and default bindings.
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

        /// @brief Creates a profile containing the map's default bindings.
        [[nodiscard]] GameWIP::Status::Types::Result<Profile> makeDefaultProfile() const;

        /// @brief Creates a profile from externally loaded binding definitions.
        [[nodiscard]] GameWIP::Status::Types::Result<Profile> makeProfile(std::span<const Types::BindingDefinition> bindings) const;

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
    ///          Callbacks must not throw.
    class ACTION_EXPORT Processor final
    {
    public:
        Processor() noexcept = default;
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

        /// @brief Changes a context's active state without synthesizing presses for held controls.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setContextActive(Types::ContextId context, bool active);

        /// @brief Returns the latest state for an action.
        [[nodiscard]] const Types::ActionState *state(Types::ActionId action) const noexcept;

        /// @brief Returns the current resolution state for one profile binding.
        [[nodiscard]] Types::BindingStatus bindingStatus(Types::BindingId binding) const noexcept;

        /// @brief Reports whether an active Text binding needs Input text events.
        [[nodiscard]] bool wantsTextInput() const noexcept;

        /// @brief Replaces the profile and resets state only for bindings whose definitions changed.
        [[nodiscard]] GameWIP::Status::Types::Result<void> applyProfile(Profile profile);

        /// @brief Borrows the currently applied editable profile.
        [[nodiscard]] const Profile &profile() const noexcept;

    private:
        friend class BindingCapture;

        explicit Processor(std::unique_ptr<Internal::ProcessorState> state) noexcept;

        std::unique_ptr<Internal::ProcessorState> state_{};
    };

    // ------------------------------------------------------------
    // Binding capture
    // ------------------------------------------------------------

    /// @brief Captures one control or an unordered chord for profile editing.
    class ACTION_EXPORT BindingCapture final
    {
    public:
        BindingCapture() noexcept = default;
        BindingCapture(const BindingCapture &) = delete;
        BindingCapture &operator=(const BindingCapture &) = delete;

        /// @brief Transfers capture state from another operation.
        BindingCapture(BindingCapture &&) noexcept;

        /// @brief Replaces this operation with another capture state.
        BindingCapture &operator=(BindingCapture &&) noexcept;
        ~BindingCapture();

        /// @brief Starts capture with optional device and control-class filters.
        [[nodiscard]] static GameWIP::Status::Types::Result<BindingCapture> create(Types::BindingCaptureOptions options = {});

        /// @brief Updates capture from one default Input event frame.
        [[nodiscard]] GameWIP::Status::Types::Result<Types::CaptureState> update(
            const Input::Types::Frame &frame,
            std::span<const Input::Types::DeviceInfo> devices,
            Types::Seconds elapsed);

        /// @brief Stops capture without producing a binding.
        void cancel() noexcept;

        /// @brief Returns captured controls after completion.
        [[nodiscard]] const Types::CapturedBinding *result() const noexcept;

        /// @brief Returns the current capture phase.
        [[nodiscard]] Types::CaptureState state() const noexcept;

    private:
        explicit BindingCapture(std::unique_ptr<Internal::BindingCaptureState> state) noexcept;

        std::unique_ptr<Internal::BindingCaptureState> state_{};
    };
} // namespace GameWIP::Action

#include "status/result.h"
