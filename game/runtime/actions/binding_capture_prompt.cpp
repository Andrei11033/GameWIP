/// @file binding_capture_prompt.cpp
/// @brief Configures and starts the runtime's interactive Action binding capture.

#include "runtime/actions/binding_capture_prompt.h"

#include "runtime/diagnostics/runtime_diagnostics.h"
#include "runtime/logging.h"

#include "desktop/dialogs.h"
#include "logger/logging.h"

#include <algorithm>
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
        inline constexpr Prompt::OptionId kFirstOption{1};
        inline constexpr Prompt::OptionId kSecondOption{2};
        inline constexpr Prompt::OptionId kThirdOption{3};

        struct CaptureRequest
        {
            bool bind = true;
            RebindTarget target = RebindTarget::ButtonTest;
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

        [[nodiscard]] std::optional<double> chooseNumber(
            GameWIP::Desktop::Window &window,
            std::string_view heading,
            std::string_view message,
            double initialValue,
            double minimum,
            double maximum)
        {
            const auto dialog = GameWIP::Desktop::Dialogs::showNumberInput({
                .owner = &window,
                .title = "Configure binding",
                .message = message,
                .initialValue = initialValue,
                .minimum = minimum,
                .maximum = maximum,
            });
            if(!dialog.ok())
            {
                Diagnostics::reportWarning(LogArea::Runtime, heading, dialog.status());
                return std::nullopt;
            }
            if(dialog.value().outcome != Dialogs::Outcome::Accepted)
            {
                return std::nullopt;
            }
            return dialog.value().value;
        }

        [[nodiscard]] std::optional<CaptureRequest> chooseTarget(GameWIP::Desktop::Window &window, const Action::Types::Binding::Captured &captured)
        {
            constexpr Prompt::OptionId kButton{1};
            constexpr Prompt::OptionId kScalar{2};
            constexpr Prompt::OptionId kVector2{3};
            constexpr Prompt::OptionId kKeepCaptured{4};
            constexpr std::array buttons{
                Prompt::Button{.id = kContinue, .label = "Continue", .description = "Choose the binding behavior"},
                Prompt::Button{.id = kCancel, .label = "Cancel", .description = "Discard this capture; keep the profile unchanged"},
            };
            constexpr std::array anyInputOptions{
                Prompt::Option{.id = kButton, .label = "Button test"},
                Prompt::Option{.id = kScalar, .label = "Scalar test"},
                Prompt::Option{.id = kVector2, .label = "Vector2 test"},
                Prompt::Option{.id = kKeepCaptured, .label = "Inspect only (do not bind)"},
            };
            constexpr std::array numericInputOptions{
                Prompt::Option{.id = kScalar, .label = "Scalar test"},
                Prompt::Option{.id = kVector2, .label = "Vector2 test"},
                Prompt::Option{.id = kKeepCaptured, .label = "Inspect only (do not bind)"},
            };
            const bool capturedRelativeValue = [&captured]
            {
                const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured.source);
                return value != nullptr && value->reporting == GameWIP::Input::Types::ReportingMode::Relative;
            }();
            const bool capturedChord = std::holds_alternative<Action::Types::Binding::CapturedChord>(captured.source);
            const std::span<const Prompt::Option> options =
                capturedRelativeValue ? std::span<const Prompt::Option>{numericInputOptions} : std::span<const Prompt::Option>{anyInputOptions};
            const std::string_view message = capturedChord ? "Captured a discrete control or chord. Choose an action or inspect it without binding."
                                             : capturedRelativeValue
                                                 ? "Captured a relative control. Choose a numeric action or inspect it without binding."
                                                 : "Captured an absolute numeric control. Choose an action or inspect it without binding.";
            const Prompt::OptionId defaultOption = capturedChord ? kButton : kScalar;

            const auto dialog = GameWIP::Desktop::Dialogs::showPrompt({
                .owner = &window,
                .title = "Configure binding",
                .heading = "Captured input",
                .message = message,
                .severity = Dialogs::Severity::Information,
                .buttons = buttons,
                .defaultButton = kContinue,
                .cancelButton = kCancel,
                .options = options,
                .defaultOption = defaultOption,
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

            if(*selection.option == kKeepCaptured)
            {
                return CaptureRequest{.bind = false};
            }

            return CaptureRequest{
                .target = *selection.option == kButton   ? RebindTarget::ButtonTest
                          : *selection.option == kScalar ? RebindTarget::ScalarTest
                                                         : RebindTarget::Vector2Test,
                .editMode = selection.checkBoxChecked.value_or(false) ? BindingEditMode::Add : BindingEditMode::Replace,
            };
        }

        // ------------------------------------------------------------
        // Binding source and gesture selection
        // ------------------------------------------------------------

        [[nodiscard]] std::optional<BindingSourceMode> chooseSourceMode(
            GameWIP::Desktop::Window &window,
            RebindTarget target,
            const Action::Types::Binding::Captured &captured)
        {
            if(std::holds_alternative<Action::Types::Binding::CapturedChord>(captured.source))
            {
                return BindingSourceMode::Chord;
            }

            const auto *value = std::get_if<Action::Types::Binding::CapturedValue>(&captured.source);
            if(value == nullptr)
            {
                return std::nullopt;
            }
            if(value->reporting == GameWIP::Input::Types::ReportingMode::Relative)
            {
                return BindingSourceMode::ContinuousValue;
            }
            if(target == RebindTarget::ButtonTest)
            {
                return BindingSourceMode::AxisThreshold;
            }

            constexpr std::array options{
                Prompt::Option{.id = kFirstOption, .label = "Threshold trigger"},
                Prompt::Option{.id = kSecondOption, .label = "Continuous value"},
            };
            const std::string_view message = target == RebindTarget::ScalarTest
                                                 ? "Use this numeric control as a threshold trigger or as a continuous scalar value."
                                                 : "Use this numeric control as a threshold trigger or as a continuous vector component.";
            const auto selected = chooseOption(window, "Choose how to use the numeric control", message, options, kSecondOption);
            if(!selected.has_value())
            {
                return std::nullopt;
            }
            return *selected == kFirstOption ? BindingSourceMode::AxisThreshold : BindingSourceMode::ContinuousValue;
        }

        [[nodiscard]] std::optional<Action::Types::ActionComponent> chooseVectorComponent(GameWIP::Desktop::Window &window)
        {
            constexpr std::array options{
                Prompt::Option{.id = kFirstOption, .label = "X"},
                Prompt::Option{.id = kSecondOption, .label = "Y"},
            };
            const auto selected = chooseOption(window, "Choose vector component", "Choose where this binding contributes.", options, kFirstOption);
            if(!selected.has_value())
            {
                return std::nullopt;
            }
            return *selected == kFirstOption ? Action::Types::ActionComponent::X : Action::Types::ActionComponent::Y;
        }

        [[nodiscard]] std::optional<float> chooseScale(GameWIP::Desktop::Window &window, std::string_view heading, std::string_view message)
        {
            const auto scale = chooseNumber(window, heading, message, 1.0, -4.0, 4.0);
            return scale.has_value() ? std::optional<float>{static_cast<float>(*scale)} : std::nullopt;
        }

        [[nodiscard]] std::optional<Action::Types::Binding::ValueSettings> chooseValueSettings(GameWIP::Desktop::Window &window)
        {
            using DeadzoneMode = Action::Types::Binding::DeadzoneMode;
            Action::Types::Binding::ValueSettings settings{};

            constexpr std::array options{
                Prompt::Option{.id = kFirstOption, .label = "Use defaults (linear, scale 1, no deadzone)"},
                Prompt::Option{.id = kSecondOption, .label = "Customize value shaping"},
            };
            const auto selected = chooseOption(
                window,
                "Choose value settings",
                "Defaults pass the numeric input through unchanged. Customize its scale, deadzone, curve, and direction if needed.",
                options,
                kFirstOption);
            if(!selected.has_value())
            {
                return std::nullopt;
            }
            if(*selected == kFirstOption)
            {
                return settings;
            }

            const auto scale = chooseScale(window, "Set value scale", "Enter a multiplier from -4 to 4.");
            if(!scale.has_value())
            {
                return std::nullopt;
            }
            settings.scale = *scale;

            constexpr std::array modes{
                Prompt::Option{.id = kFirstOption, .label = "No deadzone"},
                Prompt::Option{.id = kSecondOption, .label = "Per-component deadzone"},
                Prompt::Option{.id = kThirdOption, .label = "Radial two-component deadzone"},
            };
            const auto mode = chooseOption(window, "Choose deadzone mode", "Choose how near-neutral input is suppressed.", modes, kFirstOption);
            if(!mode.has_value())
            {
                return std::nullopt;
            }
            settings.deadzone = *mode == kSecondOption ? DeadzoneMode::Axial : (*mode == kThirdOption ? DeadzoneMode::Radial : DeadzoneMode::None);

            if(settings.deadzone != DeadzoneMode::None)
            {
                const auto inner = chooseNumber(window, "Set inner deadzone", "Enter the inner deadzone from 0 to 0.95.", 0.0, 0.0, 0.95);
                if(!inner.has_value())
                {
                    return std::nullopt;
                }
                const auto outer = chooseNumber(
                    window,
                    "Set outer deadzone",
                    "Enter an outer deadzone greater than the inner deadzone and no greater than 1.",
                    std::max(0.01, *inner + 0.01),
                    *inner + 0.01,
                    1.0);
                if(!outer.has_value())
                {
                    return std::nullopt;
                }
                settings.innerDeadzone = static_cast<float>(*inner);
                settings.outerDeadzone = static_cast<float>(*outer);
            }

            const auto exponent = chooseNumber(window, "Set response curve", "Enter a curve exponent from 0.1 to 4.", 1.0, 0.1, 4.0);
            if(!exponent.has_value())
            {
                return std::nullopt;
            }
            settings.curveExponent = static_cast<float>(*exponent);

            constexpr std::array directions{
                Prompt::Option{.id = kFirstOption, .label = "Normal"},
                Prompt::Option{.id = kSecondOption, .label = "Inverted"},
            };
            const auto direction = chooseOption(window, "Choose input direction", "Invert the resulting value if needed.", directions, kFirstOption);
            if(!direction.has_value())
            {
                return std::nullopt;
            }
            settings.invert = *direction == kSecondOption;
            return settings;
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
            constexpr std::array conditions{
                Prompt::Option{.id = Prompt::OptionId{1}, .label = "Above a threshold"},
                Prompt::Option{.id = Prompt::OptionId{2}, .label = "Below a threshold"},
                Prompt::Option{.id = Prompt::OptionId{3}, .label = "Within a range"},
                Prompt::Option{.id = Prompt::OptionId{4}, .label = "Outside a range"},
            };
            const auto condition = chooseOption(
                window,
                "Choose the numeric condition",
                "Above suits positive values; Below suits negative values. Within and Outside use a centered range.",
                conditions,
                Prompt::OptionId{1});
            if(!condition.has_value())
            {
                return std::nullopt;
            }
            const Condition selectedCondition = *condition == Prompt::OptionId{2}   ? Condition::Below
                                                : *condition == Prompt::OptionId{3} ? Condition::WithinRange
                                                : *condition == Prompt::OptionId{4} ? Condition::OutsideRange
                                                                                    : Condition::Above;
            Action::Types::Binding::AxisThreshold threshold{};
            threshold.condition = selectedCondition;

            // Configure the activation boundary and its hysteresis explicitly.
            if(selectedCondition == Condition::Above)
            {
                const auto activation =
                    chooseNumber(window, "Set activation threshold", "Enter the value that activates the binding.", 0.5, -1.0, 1.0);
                if(!activation.has_value())
                {
                    return std::nullopt;
                }
                const auto release = chooseNumber(
                    window,
                    "Set release threshold",
                    "Enter a value no greater than the activation threshold.",
                    std::max(-1.0, *activation - 0.1),
                    -1.0,
                    *activation);
                if(!release.has_value())
                {
                    return std::nullopt;
                }
                threshold.activationHigh = static_cast<float>(*activation);
                threshold.releaseHigh = static_cast<float>(*release);
                threshold.activationLow = -1.0F;
                threshold.releaseLow = -1.0F;
            }
            else if(selectedCondition == Condition::Below)
            {
                const auto activation =
                    chooseNumber(window, "Set activation threshold", "Enter the value that activates the binding.", -0.5, -1.0, 1.0);
                if(!activation.has_value())
                {
                    return std::nullopt;
                }
                const auto release = chooseNumber(
                    window,
                    "Set release threshold",
                    "Enter a value no less than the activation threshold.",
                    std::min(1.0, *activation + 0.1),
                    *activation,
                    1.0);
                if(!release.has_value())
                {
                    return std::nullopt;
                }
                threshold.activationLow = static_cast<float>(*activation);
                threshold.releaseLow = static_cast<float>(*release);
                threshold.activationHigh = 1.0F;
                threshold.releaseHigh = 1.0F;
            }
            else
            {
                const bool within = selectedCondition == Condition::WithinRange;
                const auto activationLow =
                    chooseNumber(window, "Set lower activation bound", "Enter the lower edge of the active range.", -0.5, -1.0, 0.0);
                if(!activationLow.has_value())
                {
                    return std::nullopt;
                }
                const auto activationHigh =
                    chooseNumber(window, "Set upper activation bound", "Enter the upper edge of the active range.", 0.5, *activationLow, 1.0);
                if(!activationHigh.has_value())
                {
                    return std::nullopt;
                }
                const double releaseLowDefault = within ? std::max(-1.0, *activationLow - 0.1) : std::min(0.0, *activationLow + 0.1);
                const auto releaseLow = chooseNumber(
                    window,
                    "Set lower release bound",
                    within ? "Enter a lower bound no greater than the activation range." : "Enter a lower bound inside the activation range.",
                    releaseLowDefault,
                    within ? -1.0 : *activationLow,
                    within ? *activationLow : 0.0);
                if(!releaseLow.has_value())
                {
                    return std::nullopt;
                }
                const double releaseHighDefault = within ? std::min(1.0, *activationHigh + 0.1) : std::max(0.0, *activationHigh - 0.1);
                const auto releaseHigh = chooseNumber(
                    window,
                    "Set upper release bound",
                    within ? "Enter an upper bound no less than the activation range." : "Enter an upper bound inside the activation range.",
                    releaseHighDefault,
                    within ? *activationHigh : 0.0,
                    within ? 1.0 : *activationHigh);
                if(!releaseHigh.has_value())
                {
                    return std::nullopt;
                }

                threshold.activationLow = static_cast<float>(*activationLow);
                threshold.activationHigh = static_cast<float>(*activationHigh);
                threshold.releaseLow = static_cast<float>(*releaseLow);
                threshold.releaseHigh = static_cast<float>(*releaseHigh);
            }

            return threshold;
        }

        // ------------------------------------------------------------
        // Assemble capture settings
        // ------------------------------------------------------------

        [[nodiscard]] std::optional<CaptureRequest> configureCapturedBinding(
            GameWIP::Desktop::Window &window,
            const Action::Types::Binding::Captured &captured)
        {
            std::optional<CaptureRequest> request = chooseTarget(window, captured);
            if(!request.has_value())
            {
                return std::nullopt;
            }
            if(!request->bind)
            {
                return request;
            }

            const auto source = chooseSourceMode(window, request->target, captured);
            if(!source.has_value())
            {
                return std::nullopt;
            }
            request->settings.source = *source;

            const auto *capturedValue = std::get_if<Action::Types::Binding::CapturedValue>(&captured.source);
            if(capturedValue != nullptr)
            {
                request->settings.reporting = capturedValue->reporting;
            }

            if(request->target == RebindTarget::Vector2Test)
            {
                const auto component = chooseVectorComponent(window);
                if(!component.has_value())
                {
                    return std::nullopt;
                }
                request->settings.target = *component;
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

            if(request->settings.source == BindingSourceMode::Chord || request->settings.source == BindingSourceMode::AxisThreshold)
            {
                if(request->target != RebindTarget::ButtonTest)
                {
                    const auto scale = chooseScale(window, "Set control scale", "Enter the signed contribution from -4 to 4.");
                    if(!scale.has_value())
                    {
                        return std::nullopt;
                    }
                    request->settings.scale = *scale;
                }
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
            else if(request->settings.source == BindingSourceMode::ContinuousValue)
            {
                const auto valueSettings = chooseValueSettings(window);
                if(!valueSettings.has_value())
                {
                    return std::nullopt;
                }
                request->settings.valueSettings = *valueSettings;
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
        // Finish a captured-control decision before starting another capture.
        if(const Action::Types::Binding::Captured *captured = actions.capturedControl(); captured != nullptr)
        {
            const auto request = configureCapturedBinding(window, *captured);
            previousActionUpdateAt = std::chrono::steady_clock::now();
            if(!consumePromptInput(input, frame, actions, summary))
            {
                actions.discardCapturedControl();
                return;
            }

            if(!request.has_value())
            {
                actions.discardCapturedControl();
                Logger::debug(LogArea::Runtime, "Binding setup cancelled; current bindings unchanged");
                return;
            }
            if(!request->bind)
            {
                Logger::info(LogArea::Runtime, "Captured control reported; profile unchanged");
                actions.discardCapturedControl();
                return;
            }

            const auto bindStatus = actions.bindCapturedControl(request->target, request->editMode, request->settings);
            if(!bindStatus.ok())
            {
                actions.discardCapturedControl();
                Diagnostics::reportWarning(LogArea::Runtime, "Could not add the captured control to the Action profile", bindStatus.status());
            }
            return;
        }

        if(!actions.takeRebindRequest())
        {
            return;
        }

        const auto captureStatus = actions.beginControlCapture(frame);
        if(!captureStatus.ok())
        {
            Diagnostics::reportWarning(LogArea::Runtime, "Could not start binding capture", captureStatus.status());
            return;
        }

        Logger::info(
            LogArea::Runtime,
            "Binding capture started (30 s): press/release controls for a chord; move a numeric control and hold still for 0.2 s; Escape cancels");
    }
} // namespace GameWIP::Game::Runtime::Internal
