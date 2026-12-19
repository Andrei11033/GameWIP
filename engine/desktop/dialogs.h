/// @file dialogs.h
/// @brief Native file, folder, message, prompt, and operation-progress dialogs.

#pragma once

#include "desktop/desktop_export.h"
#include "filesystem/path.h"
#include "status/result.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace GameWIP::Desktop
{
    class Window;

    namespace Internal
    {
        struct ProgressDialogAccess;
        struct ProgressDialogState;
    } // namespace Internal
} // namespace GameWIP::Desktop

namespace GameWIP::Desktop::Types::Dialogs
{
    /// @brief Domain outcome of a successfully executed native dialog.
    enum class Outcome : std::uint8_t
    {
        Accepted, ///< The dialog completed successfully with a non-cancel semantic selection.
        Cancelled ///< The user dismissed or cancelled the dialog without an operation failure.
    };

    /// @brief Semantic severity used to select a native dialog icon.
    enum class Severity : std::uint8_t
    {
        None,        ///< No semantic severity or severity icon.
        Information, ///< Informational content.
        Warning,     ///< Content that warrants caution.
        Error        ///< Content describing an error or failed operation.
    };
} // namespace GameWIP::Desktop::Types::Dialogs

namespace GameWIP::Desktop::Types::Dialogs::File
{
    /// @brief One portable file-type filter.
    struct Filter
    {
        std::string_view name; ///< Display name shown for the filter.
        /// @brief Non-empty extensions; compound forms such as @c tar.gz are valid.
        /// Each extension has no leading period, wildcard syntax, semicolon, path separator, or embedded NUL.
        /// An empty span means all files.
        std::span<const std::string_view> extensions;
    };

    /// @brief Description shared by single- and multiple-file open dialogs.
    struct OpenDescription
    {
        // Owner and title
        Window *owner = nullptr; ///< Optional live owner Window on the calling thread.
        std::string_view title;  ///< UTF-8 dialog title; empty selects backend wording.

        // Filters and initial location
        std::span<const Filter> filters;                 ///< Ordered, call-scoped file filters; empty permits all files.
        std::optional<std::size_t> preferredFilterIndex; ///< Optional zero-based initial filter index.
        FileSystem::Types::Path suggestedDirectory;      ///< Optional initial directory suggestion.
    };

    /// @brief Description of a save-file dialog.
    struct SaveDescription
    {
        // Owner and title
        Window *owner = nullptr; ///< Optional live owner Window on the calling thread.
        std::string_view title;  ///< UTF-8 dialog title; empty selects backend wording.

        // Filters and initial location
        std::span<const Filter> filters;                 ///< Ordered, call-scoped file filters; empty permits all files.
        std::optional<std::size_t> preferredFilterIndex; ///< Optional zero-based initial filter index.
        FileSystem::Types::Path suggestedDirectory;      ///< Optional initial directory suggestion.

        // Suggested save name
        std::string_view suggestedFileName; ///< Optional UTF-8 initial file name.
        /// @brief Optional default extension.
        /// When non-empty, it has no leading period, wildcard syntax, path separator, or embedded NUL.
        std::string_view suggestedExtension;
    };

    /// @brief Description shared by single- and multiple-folder selection.
    struct FolderDescription
    {
        // Owner and title
        Window *owner = nullptr; ///< Optional live owner Window on the calling thread.
        std::string_view title;  ///< UTF-8 dialog title; empty selects backend wording.

        // Initial location
        FileSystem::Types::Path suggestedDirectory; ///< Optional initial directory suggestion.
    };

    /// @brief Result containing at most one native path.
    struct Selection
    {
        Outcome outcome = Outcome::Cancelled;           ///< User outcome when the operation succeeds.
        FileSystem::Types::Path path;                   ///< Selected path when @c outcome is Accepted.
        std::optional<std::size_t> selectedFilterIndex; ///< Zero-based selected filter index when the dialog reports one.
    };

    /// @brief Result containing an ordered list of native paths.
    struct SelectionList
    {
        Outcome outcome = Outcome::Cancelled;           ///< User outcome when the operation succeeds.
        std::vector<FileSystem::Types::Path> paths;     ///< Selected paths in backend order when accepted.
        std::optional<std::size_t> selectedFilterIndex; ///< Zero-based selected filter index when the dialog reports one.
    };
} // namespace GameWIP::Desktop::Types::Dialogs::File

namespace GameWIP::Desktop::Dialogs
{
    /// @brief Shows a synchronous native single-file open dialog.
    /// @param description Call-scoped owner, text, filter, and initial-directory settings.
    /// @return Operation status, user outcome, selected path, and selected filter.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::File::Selection> openFile(
        const Types::Dialogs::File::OpenDescription &description) noexcept;

    /// @brief Shows a synchronous native multiple-file open dialog.
    /// @param description Call-scoped owner, text, filter, and initial-directory settings.
    /// @return Operation status, user outcome, selected paths, and selected filter.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::File::SelectionList> openFiles(
        const Types::Dialogs::File::OpenDescription &description) noexcept;

    /// @brief Shows a synchronous native save-file dialog.
    /// @param description Call-scoped owner, text, filter, and save-name settings.
    /// @return Operation status, user outcome, selected path, and selected filter.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::File::Selection> saveFile(
        const Types::Dialogs::File::SaveDescription &description) noexcept;

    /// @brief Shows a synchronous native single-folder selection dialog.
    /// @param description Call-scoped owner, title, and initial-directory settings.
    /// @return Operation status, user outcome, and selected folder path.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::File::Selection> selectFolder(
        const Types::Dialogs::File::FolderDescription &description) noexcept;

    /// @brief Shows a synchronous native multiple-folder selection dialog.
    /// @param description Call-scoped owner, title, and initial-directory settings.
    /// @return Operation status, user outcome, and selected folder paths.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::File::SelectionList> selectFolders(
        const Types::Dialogs::File::FolderDescription &description) noexcept;
} // namespace GameWIP::Desktop::Dialogs

namespace GameWIP::Desktop::Types::Dialogs::Message
{
    /// @brief Portable fixed button combinations for a message dialog.
    enum class Buttons : std::uint8_t
    {
        Ok,          ///< One affirmative OK button.
        OkCancel,    ///< OK and Cancel buttons.
        YesNo,       ///< Yes and No buttons.
        YesNoCancel, ///< Yes, No, and Cancel buttons.
        RetryCancel  ///< Retry and Cancel buttons.
    };

    /// @brief Portable identity of a message-dialog button.
    enum class Button : std::uint8_t
    {
        None,   ///< No button or no explicit default button.
        Ok,     ///< Affirmative OK button.
        Cancel, ///< Cancellation button or dismissal affordance.
        Yes,    ///< Affirmative Yes button.
        No,     ///< Negative No button.
        Retry   ///< Retry button.
    };

    /// @brief Call-scoped description of a fixed-button message dialog.
    struct Description
    {
        // Owner and message content
        Window *owner = nullptr;  ///< Optional live owner Window on the calling thread.
        std::string_view title;   ///< UTF-8 dialog title.
        std::string_view message; ///< UTF-8 primary message.

        // Button and severity policy
        Buttons buttons = Buttons::Ok;       ///< Fixed button combination to present.
        Button defaultButton = Button::None; ///< Optional default button; must belong to @c buttons.
        Severity severity = Severity::None;  ///< Semantic severity used for native presentation.
    };

    /// @brief Result of a message-dialog operation.
    struct Selection
    {
        Outcome outcome = Outcome::Cancelled; ///< User outcome when the operation succeeds.
        Button button = Button::None;         ///< Selected button, or Cancel/None when dismissed as documented.
    };
} // namespace GameWIP::Desktop::Types::Dialogs::Message

namespace GameWIP::Desktop::Dialogs
{
    /// @brief Shows a synchronous native message with a fixed portable button set.
    /// @param description Call-scoped owner, text, severity, and button settings.
    /// @return Operation status, user outcome, and selected portable button.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::Message::Selection> showMessage(
        const Types::Dialogs::Message::Description &description) noexcept;
} // namespace GameWIP::Desktop::Dialogs

namespace GameWIP::Desktop::Types::Dialogs::Prompt
{
    /// @brief Opaque caller-defined prompt-button identity.
    struct ButtonId
    {
        std::uint32_t value = 0; ///< Caller-defined nonzero identity; zero is invalid.

        /// @brief Reports whether this identity is usable.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return value != 0;
        }

        /// @brief Returns the invalid id (`value` 0).
        [[nodiscard]] static constexpr ButtonId invalid() noexcept
        {
            return {};
        }

        friend constexpr bool operator==(ButtonId left, ButtonId right) noexcept = default;
    };

    /// @brief Opaque caller-defined prompt-option identity.
    struct OptionId
    {
        std::uint32_t value = 0; ///< Caller-defined nonzero identity; zero is invalid.

        /// @brief Reports whether this identity is usable.
        [[nodiscard]] constexpr bool isValid() const noexcept
        {
            return value != 0;
        }

        /// @brief Returns the invalid id (`value` 0).
        [[nodiscard]] static constexpr OptionId invalid() noexcept
        {
            return {};
        }

        friend constexpr bool operator==(OptionId left, OptionId right) noexcept = default;
    };

    /// @brief One caller-defined prompt action.
    struct Button
    {
        ButtonId id;                  ///< Unique nonzero identity within the prompt.
        std::string_view label;       ///< UTF-8 action label.
        std::string_view description; ///< Optional UTF-8 explanatory secondary text associated with the action.
    };

    /// @brief One mutually exclusive prompt option.
    struct Option
    {
        OptionId id;            ///< Unique nonzero identity within the prompt.
        std::string_view label; ///< UTF-8 option label.
    };

    /// @brief Optional prompt checkbox and its initial state.
    struct CheckBox
    {
        std::string_view label; ///< Non-empty UTF-8 checkbox label.
        bool checked = false;   ///< Initial checked state.
    };

    /// @brief Call-scoped description of a caller-defined prompt.
    struct Description
    {
        // Owner and prompt content
        Window *owner = nullptr;            ///< Optional live owner Window on the calling thread.
        std::string_view title;             ///< UTF-8 dialog title.
        std::string_view heading;           ///< UTF-8 prominent heading.
        std::string_view message;           ///< UTF-8 primary message.
        Severity severity = Severity::None; ///< Semantic severity used for native presentation.

        // Actions and options
        std::span<const Button> buttons;       ///< Non-empty, call-scoped actions with unique valid IDs.
        std::optional<ButtonId> defaultButton; ///< Optional default action; when present, must be in @c buttons.
        std::optional<ButtonId> cancelButton;  ///< Optional cancellation action; when present, must be in @c buttons.
        std::span<const Option> options;       ///< Call-scoped mutually exclusive options with unique valid IDs.
        std::optional<OptionId> defaultOption; ///< Optional initial option; when present, must be in @c options.

        // Supplemental content and initial state
        std::string_view details;          ///< Optional UTF-8 expandable details.
        std::string_view supplementalText; ///< Optional UTF-8 supplemental text.
        std::optional<CheckBox> checkBox;  ///< Optional checkbox description and initial state.
    };

    /// @brief Result of a caller-defined prompt operation.
    struct Selection
    {
        Outcome outcome = Outcome::Cancelled; ///< User outcome when the operation succeeds.
        std::optional<ButtonId> button;       ///< Selected action identity, or nullopt after dismissal without one.
        std::optional<OptionId> option;       ///< Final selected option identity, or nullopt when none is selected.
        std::optional<bool> checkBoxChecked;  ///< Final checkbox state when a checkbox was presented.
    };
} // namespace GameWIP::Desktop::Types::Dialogs::Prompt

namespace GameWIP::Desktop::Dialogs
{
    /// @brief Shows a synchronous native prompt with caller-defined choices.
    /// @param description Call-scoped owner, content, actions, options, and checkbox settings.
    /// @return Operation status, user outcome, selected identities, and final checkbox state.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::Prompt::Selection> showPrompt(
        const Types::Dialogs::Prompt::Description &description) noexcept;
} // namespace GameWIP::Desktop::Dialogs

namespace GameWIP::Desktop::Types::Dialogs::NumberInput
{
    /// @brief Call-scoped description of a bounded decimal-value prompt.
    struct Description
    {
        // Owner and prompt content
        Window *owner = nullptr;  ///< Optional live owner Window on the calling thread.
        std::string_view title;   ///< UTF-8 dialog title.
        std::string_view message; ///< UTF-8 instruction shown above the edit field.

        // Initial value and accepted range
        double initialValue = 0.0; ///< Initial decimal value, within [minimum, maximum].
        double minimum = 0.0;      ///< Inclusive lower bound.
        double maximum = 1.0;      ///< Inclusive upper bound.
    };

    /// @brief Result of a bounded decimal-value prompt.
    struct Selection
    {
        Outcome outcome = Outcome::Cancelled; ///< User outcome when the operation succeeds.
        double value = 0.0;                   ///< Accepted value; meaningful only when @c outcome is Accepted.
    };
} // namespace GameWIP::Desktop::Types::Dialogs::NumberInput

namespace GameWIP::Desktop::Dialogs
{
    /// @brief Shows a synchronous native prompt for a decimal value within an inclusive range.
    /// @details The edit field uses a period as the decimal separator on every host.
    /// @param description Owner, visible text, initial value, and accepted bounds.
    /// @return Operation status and accepted value or cancellation outcome.
    [[nodiscard]] DESKTOP_EXPORT GameWIP::Status::Types::Result<Types::Dialogs::NumberInput::Selection> showNumberInput(
        const Types::Dialogs::NumberInput::Description &description) noexcept;
} // namespace GameWIP::Desktop::Dialogs

namespace GameWIP::Desktop::Types::Dialogs::Progress
{
    /// @brief Visual mode of an operation-progress presentation.
    enum class Mode : std::uint8_t
    {
        Determinate,  ///< Displays the retained numeric progress value.
        Indeterminate ///< Displays ongoing activity without a numeric completion estimate.
    };

    /// @brief Initial settings for a modeless operation-progress presentation.
    struct Description
    {
        // Owner and progress text
        Window *owner = nullptr;  ///< Borrowed owner; its Window object must outlive this open ProgressDialog lifetime.
        std::string_view title;   ///< UTF-8 window title, borrowed only during open().
        std::string_view heading; ///< UTF-8 prominent heading, borrowed only during open().
        std::string_view message; ///< UTF-8 operation message, borrowed only during open().

        // Progress and cancellation policy
        Mode presentationMode = Mode::Indeterminate; ///< Initial visual progress mode.
        double progress = 0.0;                       ///< Initial normalized value in [0, 1].
        bool showProgressIndicator = true;           ///< Whether to display the native progress indicator.
        bool cancelable = false;                     ///< Whether user cancellation requests are exposed.
        bool blocksOwner = true;                     ///< Whether a supplied owner is interaction-blocked while open.
    };
} // namespace GameWIP::Desktop::Types::Dialogs::Progress

namespace GameWIP::Desktop
{
    /// @brief Owner-thread-bound modeless native operation-progress presentation.
    class DESKTOP_EXPORT ProgressDialog final
    {
    public:
        /// @brief Constructs a closed progress-dialog owner.
        ProgressDialog() noexcept;
        ProgressDialog(const ProgressDialog &) = delete;
        ProgressDialog &operator=(const ProgressDialog &) = delete;
        ProgressDialog(ProgressDialog &&) = delete;
        ProgressDialog &operator=(ProgressDialog &&) = delete;

        /// @brief Best-effort closes the native presentation and releases retained state.
        /// @details Wrong-thread destruction transfers cleanup to the opening thread when its dispatcher remains available.
        ~ProgressDialog() noexcept;

        /// @brief Opens a modeless native progress presentation on the calling thread.
        /// @details All subsequent operations except ownedByCurrentThread() require the successful opening thread. The caller must continue pumping
        /// Desktop events.
        /// @param description Initial owner, text, mode, progress, cancellation, and blocking settings.
        /// @return Success, or a status explaining why no presentation was opened.
        [[nodiscard]] GameWIP::Status::Types::Result<void> open(const Types::Dialogs::Progress::Description &description) noexcept;
        /// @brief Reports whether a native presentation is live on its owner thread.
        [[nodiscard]] bool isOpen() const noexcept;
        /// @brief Safely reports whether the caller owns the retained lifetime.
        [[nodiscard]] bool ownedByCurrentThread() const noexcept;
        /// @brief Replaces the native window title.
        /// @param title Strict UTF-8 title with no embedded U+0000.
        /// @return Success, or a validation, ownership, lifetime, or native-operation failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setTitle(std::string_view title) noexcept;
        /// @brief Replaces the native heading.
        /// @param heading Strict UTF-8 heading with no embedded U+0000.
        /// @return Success, or a validation, ownership, lifetime, or native-operation failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setHeading(std::string_view heading) noexcept;
        /// @brief Replaces the native message.
        /// @param message Strict UTF-8 message with no embedded U+0000.
        /// @return Success, or a validation, ownership, lifetime, or native-operation failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setMessage(std::string_view message) noexcept;
        /// @brief Switches between determinate and indeterminate presentation.
        /// @param mode New visual progress mode.
        /// @return Success, or a validation, ownership, lifetime, or native-operation failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setMode(Types::Dialogs::Progress::Mode mode) noexcept;
        /// @brief Retains a normalized numeric progress value and displays it when determinate.
        /// @param progress New finite value in [0, 1].
        /// @return Success, or a validation, ownership, lifetime, or native-operation failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> setProgress(double progress) noexcept;
        /// @brief Reports whether an uncleared owner-thread cancellation request exists.
        [[nodiscard]] bool hasCancelRequest() const noexcept;
        /// @brief Clears the sticky owner-thread cancellation request.
        /// @details A call from another thread or without retained state has no effect.
        void clearCancelRequest() noexcept;
        /// @brief Closes and finalizes the retained progress lifetime.
        /// @details A successful close permits the same object to be opened again. Failed native cleanup is retained for retry.
        /// @return Success when closed or already closed; ResourceBusy on another thread; otherwise the cleanup failure.
        [[nodiscard]] GameWIP::Status::Types::Result<void> close() noexcept;

    private:
        friend struct Internal::ProgressDialogAccess;
        std::unique_ptr<Internal::ProgressDialogState> state_;
        std::atomic_uint64_t ownerThreadToken_{0};
    };
} // namespace GameWIP::Desktop
