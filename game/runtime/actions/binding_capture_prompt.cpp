/// @file binding_capture_prompt.cpp
/// @brief Configures and starts the runtime's interactive Action binding capture.

#include "runtime/actions/binding_capture_prompt.h"

#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"

#include "desktop/dialogs.h"
#include "logger/logging.h"

#include <array>
#include <chrono>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>

namespace GameWIP::Game::Runtime::Internal
{
    namespace Action = GameWIP::Action;
    namespace Dialogs = GameWIP::Desktop::Types::Dialogs;
    namespace Prompt = GameWIP::Desktop::Types::Dialogs::Prompt;
    namespace Logger = GameWIP::Logger;
    namespace Diagnostics = GameWIP::Game::RuntimeDiagnostics;
    using LogArea = GameWIP::Game::Logging::Area;

    namespace
    {
        inline constexpr Prompt::ButtonId kContinue{1};
        inline constexpr Prompt::ButtonId kCancel{2};

        struct CaptureRequest
        {
            RebindTarget target = RebindTarget::Test;
            BindingEditMode editMode = BindingEditMode::Replace;
            BindingCaptureSettings settings{};
        };

        // ------------------------------------------------------------
        // Prompt selection helpers
        // ------------------------------------------------------------

        [[nodiscard]] std::optional<Prompt::OptionId> chooseOption(
            GameWIP::Desktop::Window &window,
            std::string_view heading,
            std::string_view message,
            std::span<const Prompt::Option> options,
            Prompt::OptionId defaultOption)
        {
            constexpr std::array buttons{
                Prompt::Button{.id = kContinue, .label = "Continue"},
                Prompt::Button{.id = kCancel, .label = "Cancel"},
            };

            const auto dialog = GameWIP::Desktop::Dialogs::showPrompt({
                .owner = &window,
                .title = "Configure binding",
                .heading = heading,
                .message = message,
                .severity = Dialogs::Severity::Information,
                .buttons = buttons,
                .defaultButton = kContinue,
                .cancelButton = kCancel,
                .options = options,
                .defaultOption = defaultOption,
            });
            if(!dialog.ok())
            {
                Diagnostics::reportWarning(LogArea::Runtime, "Could not open a binding setup prompt", dialog.status());
                return std::nullopt;
            }

            const Prompt::Selection &selection = dialog.value();
            if(selection.outcome != Dialogs::Outcome::Accepted || selection.button != kContinue)
            {
                return std::nullopt;
            }
            return selection.option;
        }

        [[nodiscard]] std::optional<CaptureRequest> chooseTarget(GameWIP::Desktop::Window &window)
        {
            constexpr Prompt::OptionId kExitAction{1};
            constexpr Prompt::OptionId kTestAction{2};
            constexpr std::array buttons{
                Prompt::Button{.id = kContinue, .label = "Continue", .description = "Choose the binding behavior"},
                Prompt::Button{.id = kCancel, .label = "Cancel", .description = "Keep the current bindings"},
            };
            constexpr std::array options{
                Prompt::Option{.id = kExitAction, .label = "Exit action"},
                Prompt::Option{.id = kTestAction, .label = "Test action"},
            };

            const auto dialog = GameWIP::Desktop::Dialogs::showPrompt({
                .owner = &window,
                .title = "Configure binding",
                .heading = "Choose an action",
                .message = "Choose which action to edit. Add keeps existing bindings; otherwise they are replaced.",
                .severity = Dialogs::Severity::Information,
                .buttons = buttons,
                .defaultButton = kContinue,
                .cancelButton = kCancel,
                .options = options,
                .defaultOption = kTestAction,
                .checkBox = Prompt::CheckBox{.label = "Add as an alternative binding", .checked = false},
            });
            if(!dialog.ok())
            {
                Diagnostics::reportWarning(LogArea::Runtime, "Could not open the binding setup prompt", dialog.status());
                return std::nullopt;
            }

            const Prompt::Selection &selection = dialog.value();
            if(selection.outcome != Dialogs::Outcome::Accepted || selection.button != kContinue || !selection.option.has_value())
            {
                return std::nullopt;
            }

            return CaptureRequest{
                .target = *selection.option == kExitAction ? RebindTarget::Exit : RebindTarget::Test,
                .editMode = selection.checkBoxChecked.value_or(false) ? BindingEditMode::Add : BindingEditMode::Replace,
            };
        }

        // ------------------------------------------------------------
        // Binding source and gesture selection
        // ------------------------------------------------------------

        [[nodiscard]] std::optional<BindingSourceMode> chooseSourceMode(GameWIP::Desktop::Window &window)
        {
            constexpr Prompt::OptionId kChord{1};
            constexpr Prompt::OptionId kThreshold{2};
            constexpr Prompt::OptionId kContinuousValue{3};
            constexpr std::array options{
                Prompt::Option{.id = kChord, .label = "Discrete control or chord trigger"},
                Prompt::Option{.id = kThreshold, .label = "Absolute numeric threshold"},
                Prompt::Option{.id = kContinuousValue, .label = "Continuous numeric value"},
            };

            const auto selected = chooseOption(
                window,
                "Choose the binding type",
                "A chord uses discrete controls. A threshold triggers from an absolute numeric control; a continuous value reports numeric changes.",
                options,
                kChord);
            if(!selected.has_value())
            {
                return std::nullopt;
            }
            if(*selected == kChord)
            {
                return BindingSourceMode::Chord;
            }
            if(*selected == kThreshold)
            {
                return BindingSourceMode::AxisThreshold;
            }
            if(*selected == kContinuousValue)
            {
                return BindingSourceMode::ContinuousValue;
            }
            return std::nullopt;
        }

        [[nodiscard]] std::optional<Action::Types::Binding::Gesture> chooseGesture(GameWIP::Desktop::Window &window)
        {
            using namespace Action::Types::Binding;
            constexpr Prompt::OptionId kPress{1};
            constexpr Prompt::OptionId kRelease{2};
            constexpr Prompt::OptionId kHold{3};
            constexpr Prompt::OptionId kTap{4};
            constexpr Prompt::OptionId kRepeat{5};
            constexpr std::array options{
                Prompt::Option{.id = kPress, .label = "Press"},
                Prompt::Option{.id = kRelease, .label = "Release"},
                Prompt::Option{.id = kHold, .label = "Hold"},
                Prompt::Option{.id = kTap, .label = "Tap"},
                Prompt::Option{.id = kRepeat, .label = "Repeat"},
            };

            const auto selected = chooseOption(
                window,
                "Choose a trigger",
                "Press and Release fire on transitions. Hold waits for a duration. Tap can require multiple taps. Repeat fires on press and "
                "continues after its delay.",
                options,
                kPress);
            if(!selected.has_value())
            {
                return std::nullopt;
            }

            if(*selected == kPress)
            {
                return Gesture{Press{}};
            }
            if(*selected == kRelease)
            {
                return Gesture{Release{}};
            }
            if(*selected == kHold)
            {
                constexpr Prompt::OptionId kShort{1};
                constexpr Prompt::OptionId kMedium{2};
                constexpr Prompt::OptionId kLong{3};
                constexpr std::array durations{
                    Prompt::Option{.id = kShort, .label = "0.25 seconds"},
                    Prompt::Option{.id = kMedium, .label = "0.5 seconds"},
                    Prompt::Option{.id = kLong, .label = "1 second"},
                };
                const auto duration = chooseOption(window, "Set hold duration", "How long must the input remain active?", durations, kMedium);
                if(!duration.has_value())
                {
                    return std::nullopt;
                }
                const Action::Types::Seconds seconds = *duration == kShort  ? Action::Types::Seconds{0.25F}
                                                       : *duration == kLong ? Action::Types::Seconds{1.0F}
                                                                            : Action::Types::Seconds{0.5F};
                return Gesture{Hold{.duration = seconds}};
            }
            if(*selected == kTap)
            {
                constexpr Prompt::OptionId kSingle{1};
                constexpr Prompt::OptionId kDouble{2};
                constexpr Prompt::OptionId kTriple{3};
                constexpr std::array counts{
                    Prompt::Option{.id = kSingle, .label = "One tap"},
                    Prompt::Option{.id = kDouble, .label = "Two taps"},
                    Prompt::Option{.id = kTriple, .label = "Three taps"},
                };
                const auto count = chooseOption(window, "Set tap count", "How many short presses complete the trigger?", counts, kSingle);
                if(!count.has_value())
                {
                    return std::nullopt;
                }

                constexpr Prompt::OptionId kQuick{1};
                constexpr Prompt::OptionId kRelaxed{2};
                constexpr std::array timings{
                    Prompt::Option{.id = kQuick, .label = "Quick: 0.25 s press, 0.3 s gap"},
                    Prompt::Option{.id = kRelaxed, .label = "Relaxed: 0.5 s press, 0.5 s gap"},
                };
                const auto timing =
                    chooseOption(window, "Set tap timing", "Choose the maximum press duration and gap between taps.", timings, kQuick);
                if(!timing.has_value())
                {
                    return std::nullopt;
                }

                const std::uint8_t tapCount = *count == kDouble ? 2 : (*count == kTriple ? 3 : 1);
                const bool relaxed = *timing == kRelaxed;
                return Gesture{Tap{
                    .count = tapCount,
                    .maximumDuration = relaxed ? Action::Types::Seconds{0.5F} : Action::Types::Seconds{0.25F},
                    .maximumGap = relaxed ? Action::Types::Seconds{0.5F} : Action::Types::Seconds{0.3F},
                }};
            }
            if(*selected == kRepeat)
            {
                constexpr Prompt::OptionId kFast{1};
                constexpr Prompt::OptionId kStandard{2};
                constexpr Prompt::OptionId kSlow{3};
                constexpr std::array timings{
                    Prompt::Option{.id = kFast, .label = "Fast: 0.2 s delay, 0.05 s interval"},
                    Prompt::Option{.id = kStandard, .label = "Standard: 0.4 s delay, 0.1 s interval"},
                    Prompt::Option{.id = kSlow, .label = "Slow: 0.7 s delay, 0.25 s interval"},
                };
                const auto timing =
                    chooseOption(window, "Set repeat timing", "The trigger fires once on press, then repeats while held.", timings, kStandard);
                if(!timing.has_value())
                {
                    return std::nullopt;
                }

                if(*timing == kFast)
                {
                    return Gesture{Repeat{.initialDelay = Action::Types::Seconds{0.2F}, .interval = Action::Types::Seconds{0.05F}}};
                }
                if(*timing == kSlow)
                {
                    return Gesture{Repeat{.initialDelay = Action::Types::Seconds{0.7F}, .interval = Action::Types::Seconds{0.25F}}};
                }
                return Gesture{Repeat{.initialDelay = Action::Types::Seconds{0.4F}, .interval = Action::Types::Seconds{0.1F}}};
            }
            return std::nullopt;
        }

        // ------------------------------------------------------------
        // Axis threshold settings
        // ------------------------------------------------------------

        [[nodiscard]] std::optional<Action::Types::Binding::AxisThreshold> chooseThreshold(GameWIP::Desktop::Window &window)
        {
            using Condition = Action::Types::Binding::AxisCondition;
            constexpr Prompt::OptionId kAbove{1};
            constexpr Prompt::OptionId kBelow{2};
            constexpr Prompt::OptionId kWithin{3};
            constexpr Prompt::OptionId kOutside{4};
            constexpr std::array conditions{
                Prompt::Option{.id = kAbove, .label = "Above the threshold"},
                Prompt::Option{.id = kBelow, .label = "Below the threshold"},
                Prompt::Option{.id = kWithin, .label = "Within a range"},
                Prompt::Option{.id = kOutside, .label = "Outside a range"},
            };
            const auto condition = chooseOption(
                window,
                "Choose the numeric condition",
                "Above suits positive values; Below suits negative values. Within and Outside use a centered range.",
                conditions,
                kAbove);
            if(!condition.has_value())
            {
                return std::nullopt;
            }

            constexpr Prompt::OptionId kSensitive{1};
            constexpr Prompt::OptionId kStandard{2};
            constexpr Prompt::OptionId kFirm{3};
            constexpr std::array sensitivity{
                Prompt::Option{.id = kSensitive, .label = "Sensitive: 0.25 activation, 0.2 release"},
                Prompt::Option{.id = kStandard, .label = "Standard: 0.5 activation, 0.4 release"},
                Prompt::Option{.id = kFirm, .label = "Firm: 0.75 activation, 0.6 release"},
            };
            const auto level =
                chooseOption(window, "Set threshold sensitivity", "Set the activation threshold and its release hysteresis.", sensitivity, kStandard);
            if(!level.has_value())
            {
                return std::nullopt;
            }

            const float activation = *level == kSensitive ? 0.25F : (*level == kFirm ? 0.75F : 0.5F);
            const float release = activation * 0.8F;
            return Action::Types::Binding::AxisThreshold{
                .condition = *condition == kBelow     ? Condition::Below
                             : *condition == kWithin  ? Condition::WithinRange
                             : *condition == kOutside ? Condition::OutsideRange
                                                      : Condition::Above,
                .activationLow = -activation,
                .activationHigh = activation,
                .releaseLow = -release,
                .releaseHigh = release,
            };
        }

        // ------------------------------------------------------------
        // Assemble capture settings
        // ------------------------------------------------------------

        [[nodiscard]] std::optional<CaptureRequest> configureCapture(GameWIP::Desktop::Window &window)
        {
            std::optional<CaptureRequest> request = chooseTarget(window);
            if(!request.has_value())
            {
                return std::nullopt;
            }

            if(request->target == RebindTarget::Exit)
            {
                request->settings.source = BindingSourceMode::Chord;
            }
            else
            {
                const auto source = chooseSourceMode(window);
                if(!source.has_value())
                {
                    return std::nullopt;
                }
                request->settings.source = *source;
            }

            if(request->settings.source != BindingSourceMode::ContinuousValue)
            {
                const auto gesture = chooseGesture(window);
                if(!gesture.has_value())
                {
                    return std::nullopt;
                }
                request->settings.gesture = *gesture;
            }

            if(request->settings.source == BindingSourceMode::AxisThreshold)
            {
                const auto threshold = chooseThreshold(window);
                if(!threshold.has_value())
                {
                    return std::nullopt;
                }
                request->settings.threshold = *threshold;
            }

            return request;
        }

        // ------------------------------------------------------------
        // Consume prompt input and start capture
        // ------------------------------------------------------------

        [[nodiscard]] bool consumePromptInput(
            GameWIP::Input::System &input,
            GameWIP::Input::Types::Frame &frame,
            RuntimeActions &actions,
            EventLoopSummary &summary)
        {
            const auto baseline = input.capture(frame);
            if(!baseline.ok())
            {
                ++summary.inputCaptureFailures;
                Diagnostics::reportWarning(LogArea::Input, "Could not reset Input after the binding prompts", baseline.status());
                return false;
            }

            ++summary.inputCaptures;
            summary.inputEvents += frame.events().size();
            summary.inputEventsDropped += frame.droppedEvents();
            summary.inputObservationsDropped += frame.droppedObservations();

            const auto devices = input.devices();
            if(!devices.ok())
            {
                Diagnostics::reportWarning(LogArea::Input, "Could not get devices after the binding prompts", devices.status());
                return false;
            }

            const auto synchronizeStatus = actions.synchronizeInput(frame, devices.value());
            if(!synchronizeStatus.ok())
            {
                Diagnostics::reportWarning(LogArea::Runtime, "Could not synchronize Action after the binding prompts", synchronizeStatus.status());
                return false;
            }
            return true;
        }

        [[nodiscard]] std::string_view sourceName(BindingSourceMode source) noexcept
        {
            switch(source)
            {
            case BindingSourceMode::Automatic:
                return "automatic";
            case BindingSourceMode::Chord:
                return "chord";
            case BindingSourceMode::AxisThreshold:
                return "numeric threshold";
            case BindingSourceMode::ContinuousValue:
                return "continuous value";
            }
            return "unknown source";
        }

        [[nodiscard]] std::string_view gestureName(const Action::Types::Binding::Gesture &gesture) noexcept
        {
            using namespace Action::Types::Binding;
            return std::visit(
                [](const auto &value) -> std::string_view
                {
                    using Gesture = std::decay_t<decltype(value)>;
                    if constexpr(std::is_same_v<Gesture, Press>)
                    {
                        return "press";
                    }
                    else if constexpr(std::is_same_v<Gesture, Release>)
                    {
                        return "release";
                    }
                    else if constexpr(std::is_same_v<Gesture, Hold>)
                    {
                        return "hold";
                    }
                    else if constexpr(std::is_same_v<Gesture, Tap>)
                    {
                        return "tap";
                    }
                    else
                    {
                        return "repeat";
                    }
                },
                gesture);
        }
    } // namespace

    // ------------------------------------------------------------
    // Binding setup flow
    // ------------------------------------------------------------

    void handleBindingCaptureRequest(
        GameWIP::Desktop::Window &window,
        GameWIP::Input::System &input,
        GameWIP::Input::Types::Frame &frame,
        RuntimeActions &actions,
        EventLoopSummary &summary,
        std::chrono::steady_clock::time_point &previousActionUpdateAt)
    {
        if(!actions.takeRebindRequest())
        {
            return;
        }

        const auto request = configureCapture(window);
        previousActionUpdateAt = std::chrono::steady_clock::now();
        if(!consumePromptInput(input, frame, actions, summary))
        {
            return;
        }
        if(!request.has_value())
        {
            Logger::debug(LogArea::Runtime, "Binding setup cancelled; current bindings unchanged");
            return;
        }

        const auto captureStatus = actions.beginCapture(frame, request->target, request->editMode, request->settings);
        if(!captureStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not start binding capture", captureStatus.status());
            return;
        }

        const std::string_view actionName = request->target == RebindTarget::Exit ? "Exit" : "Test action";
        const std::string_view editName = request->editMode == BindingEditMode::Add ? "add" : "replace";
        const std::string_view source = sourceName(request->settings.source);
        const std::string_view gesture = gestureName(request->settings.gesture);
        if(request->settings.source == BindingSourceMode::ContinuousValue)
        {
            Logger::info(LogArea::Runtime, "Binding capture started (30 s): {} ({}; {})", actionName, editName, source);
        }
        else
        {
            Logger::info(LogArea::Runtime, "Binding capture started (30 s): {} ({}; {}; {})", actionName, editName, source, gesture);
        }
    }
} // namespace GameWIP::Game::Runtime::Internal
