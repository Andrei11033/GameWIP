/// @file action_test.cpp
/// @brief Public Action API tests using the default Input event stream.

#include "validation/tests/action/action_test.h"

#include "action/action.h"
#include "input/query.h"
#include "input/synthetic.h"
#include "status/result.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    namespace Action = GameWIP::Action;
    namespace Input = GameWIP::Input;
    namespace TestSupport = GameWIP::TestSupport;

    using GameWIP::Status::Types::Code;

    struct InputFixture
    {
        // Input session and synthetic controls
        Input::System system{};
        Input::Synthetic::Source source{};
        Input::Types::Frame frame{};

        // Device and element identities
        Input::Types::DeviceId primaryDevice{};
        Input::Types::ElementId keyA{};
        Input::Types::ElementId keyB{};
        Input::Types::ElementId keyC{};
        Input::Types::ElementId keyD{};
        Input::Types::ElementId axis{};
        Input::Types::ElementId axisSecond{};
        Input::Types::ElementId relativeAxis{};
        Input::Types::ElementId vector2Axis{};
        Input::Types::ElementId vectorValue{};
        Input::Types::ElementId quaternionValue{};
        Input::Types::ElementId spatialValue{};

        // Fixture lifetime and initial device
        ~InputFixture()
        {
            static_cast<void>(source.detach());
            static_cast<void>(system.close());
        }

        [[nodiscard]] bool start(bool captureSourceDetails = false, bool standardizeKeyA = false)
        {
            Input::Types::Configuration configuration{};
            configuration.enabledBackends.emplace();
            configuration.captureDeviceStates = false;
            configuration.captureControlStates = true;
            configuration.captureSourceDetails = captureSourceDetails;
            configuration.enableText = true;
            if(!system.open(configuration).ok() || !source.attach(system).ok())
            {
                return false;
            }

            const Input::Types::SyntheticDeviceDescription description{
                .name = "Action Test Device",
                .persistentKey = "action-test-device",
                .elements =
                    {
                        {.name = "Key A",
                         .persistentKey = "key-a",
                         .identity =
                             standardizeKeyA
                                 ? Input::Types::
                                       ControlIdentity{.standard = Input::Standard::Key::A, .hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x04}}
                                 : Input::Types::ControlIdentity{.hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x04}},
                         .categories = Input::Types::ControlCategory::Key,
                         .kind = Input::Types::ValueKind::Boolean},
                        {.name = "Key B",
                         .persistentKey = "key-b",
                         .categories = Input::Types::ControlCategory::Key,
                         .kind = Input::Types::ValueKind::Boolean},
                        {.name = "Key C",
                         .persistentKey = "key-c",
                         .categories = Input::Types::ControlCategory::Key,
                         .kind = Input::Types::ValueKind::Boolean},
                        {.name = "Key D",
                         .persistentKey = "key-d",
                         .categories = Input::Types::ControlCategory::Key,
                         .kind = Input::Types::ValueKind::Boolean},
                        {.name = "Axis",
                         .persistentKey = "axis",
                         .identity = {.hid = Input::Types::HidControlId{.usagePage = 0x01, .usage = 0x30}},
                         .categories = Input::Types::ControlCategory::Axis,
                         .kind = Input::Types::ValueKind::Float32,
                         .components =
                             {{.index = 0,
                               .name = "Axis",
                               .numeric =
                                   {.minimum = Input::Types::Scalar{-100.0F},
                                    .maximum = Input::Types::Scalar{100.0F},
                                    .neutral = Input::Types::Scalar{0.0F}}}}},
                        {.name = "Second Axis",
                         .persistentKey = "axis-second",
                         .categories = Input::Types::ControlCategory::Axis,
                         .kind = Input::Types::ValueKind::Float32,
                         .components =
                             {{.index = 0,
                               .name = "Second Axis",
                               .numeric =
                                   {.minimum = Input::Types::Scalar{-10.0F},
                                    .maximum = Input::Types::Scalar{10.0F},
                                    .neutral = Input::Types::Scalar{0.0F}}}}},
                        {.name = "Relative Axis",
                         .persistentKey = "relative-axis",
                         .categories = Input::Types::ControlCategory::Wheel,
                         .kind = Input::Types::ValueKind::Float32,
                         .reporting = Input::Types::ReportingMode::Relative},
                        {.name = "Vector2 Relative Wheel",
                         .persistentKey = "vector2-axis",
                         .categories = Input::Types::ControlCategory::Wheel,
                         .kind = Input::Types::ValueKind::Vector2F32,
                         .reporting = Input::Types::ReportingMode::Relative},
                        {.name = "Vector",
                         .persistentKey = "vector-value",
                         .identity = {.hid = Input::Types::HidControlId{.usagePage = 0x20, .usage = 0x73}},
                         .categories = Input::Types::ControlCategory::Sensor,
                         .kind = Input::Types::ValueKind::Vector3F32},
                        {.name = "Quaternion",
                         .persistentKey = "quaternion-value",
                         .categories = Input::Types::ControlCategory::Sensor,
                         .kind = Input::Types::ValueKind::QuaternionF32},
                        {.name = "Spatial",
                         .persistentKey = "spatial-value",
                         .categories = Input::Types::ControlCategory::Sensor,
                         .kind = Input::Types::ValueKind::Spatial},
                    },
            };
            const auto added = source.addDevice(description);
            if(!added.ok())
            {
                return false;
            }
            primaryDevice = added.value();

            const auto a = source.findElement(primaryDevice, "key-a");
            const auto b = source.findElement(primaryDevice, "key-b");
            const auto c = source.findElement(primaryDevice, "key-c");
            const auto d = source.findElement(primaryDevice, "key-d");
            const auto axisElement = source.findElement(primaryDevice, "axis");
            const auto axisSecondElement = source.findElement(primaryDevice, "axis-second");
            const auto relative = source.findElement(primaryDevice, "relative-axis");
            const auto vector2 = source.findElement(primaryDevice, "vector2-axis");
            const auto vector = source.findElement(primaryDevice, "vector-value");
            const auto quaternion = source.findElement(primaryDevice, "quaternion-value");
            const auto spatial = source.findElement(primaryDevice, "spatial-value");
            if(!a.ok() || !b.ok() || !c.ok() || !d.ok() || !axisElement.ok() || !axisSecondElement.ok() || !relative.ok() || !vector2.ok() ||
               !vector.ok() || !quaternion.ok() || !spatial.ok())
            {
                return false;
            }

            keyA = a.value();
            keyB = b.value();
            keyC = c.value();
            keyD = d.value();
            axis = axisElement.value();
            axisSecond = axisSecondElement.value();
            relativeAxis = relative.value();
            vector2Axis = vector2.value();
            vectorValue = vector.value();
            quaternionValue = quaternion.value();
            spatialValue = spatial.value();
            return capture();
        }

        // Additional descriptors and frame capture
        [[nodiscard]] bool addSecondaryAxis(std::string_view deviceKey, std::string_view elementKey, Input::Types::ElementId &element)
        {
            Input::Types::SyntheticDeviceDescription description{
                .name = "Secondary Action Test Device",
                .persistentKey = std::string(deviceKey),
                .elements =
                    {{.name = "Secondary Axis",
                      .persistentKey = std::string(elementKey),
                      .categories = Input::Types::ControlCategory::Axis,
                      .kind = Input::Types::ValueKind::Float32}},
            };
            const auto added = source.addDevice(description);
            if(!added.ok())
            {
                return false;
            }
            const auto resolved = source.findElement(added.value(), elementKey);
            if(!resolved.ok())
            {
                return false;
            }
            element = resolved.value();
            return true;
        }

        [[nodiscard]] bool capture()
        {
            return system.capture(frame).ok();
        }

        [[nodiscard]] std::span<const Input::Types::DeviceInfo> devices() const
        {
            const auto result = system.devices();
            return result.ok() ? result.value() : std::span<const Input::Types::DeviceInfo>{};
        }

        // Descriptor and binding helpers
        [[nodiscard]] const Input::Types::DeviceInfo *primaryDescriptor() const
        {
            return Input::Query::findDevice(devices(), primaryDevice);
        }

        [[nodiscard]] Action::Types::Binding::ControlSelector selector(
            std::string_view persistentKey,
            Input::Types::ControlKind controlKind,
            Input::Types::ValueKind valueKind,
            Input::Types::ReportingMode reporting = Input::Types::ReportingMode::Absolute) const
        {
            return Action::Types::Binding::ControlSelector::matching(
                {},
                {
                    .persistentKey = std::string(persistentKey),
                    .controlKind = controlKind,
                    .valueKind = valueKind,
                    .reporting = reporting,
                    .singleControl = true,
                });
        }

        [[nodiscard]] bool update(Action::Processor &processor, float elapsed = 0.016F)
        {
            if(!capture())
            {
                return false;
            }
            const auto result = processor.update(frame, devices(), Action::Types::Seconds{elapsed});
            return result.ok();
        }
    };

    struct CallbackCounts
    {
        // Callback totals
        int triggered = 0;
        int activated = 0;
        int activeFrames = 0;
        int deactivated = 0;
        int valuesChanged = 0;
        int textReceived = 0;

        // Last callback values
        Action::Types::Binding::TriggerKind lastTrigger = Action::Types::Binding::TriggerKind::Press;
        Action::Types::Binding::ControlRef lastTriggerControl{};
        Action::Types::ActionValue lastActionValue{};
        Input::Types::Value lastInputValue{};
        Input::Types::SurfaceId lastTextSurface{};
        std::string text{};
    };

    struct ProfileApplyAttempt
    {
        Action::Processor *processor = nullptr;
        const Action::Profile *profile = nullptr;
        Code result = Code::Success;
        int attempts = 0;
    };

    void onTriggered(void *userData, const Action::Types::Binding::TriggerEvent &event)
    {
        auto &counts = *static_cast<CallbackCounts *>(userData);
        ++counts.triggered;
        counts.lastTrigger = event.trigger;
        counts.lastTriggerControl = event.control;
    }

    void onActivated(void *userData, const Action::Types::StateEvent &)
    {
        ++static_cast<CallbackCounts *>(userData)->activated;
    }

    void whileActive(void *userData, const Action::Types::StateEvent &)
    {
        ++static_cast<CallbackCounts *>(userData)->activeFrames;
    }

    void onDeactivated(void *userData, const Action::Types::StateEvent &)
    {
        ++static_cast<CallbackCounts *>(userData)->deactivated;
    }

    void applyProfileOnDeactivated(void *userData, const Action::Types::StateEvent &)
    {
        auto &attempt = *static_cast<ProfileApplyAttempt *>(userData);
        ++attempt.attempts;
        const auto result = attempt.processor->applyProfile(*attempt.profile);
        attempt.result = result.status().code();
    }

    void onValueChanged(void *userData, const Action::Types::ValueChangeEvent &event)
    {
        auto &counts = *static_cast<CallbackCounts *>(userData);
        ++counts.valuesChanged;
        counts.lastActionValue = event.value;
        counts.lastInputValue = event.inputValue;
    }

    void onText(
        void *userData,
        Action::Types::ActionId,
        Action::Types::Binding::Id,
        Input::Types::SurfaceId surface,
        const Input::Types::TextEvent &event)
    {
        auto &counts = *static_cast<CallbackCounts *>(userData);
        ++counts.textReceived;
        counts.lastTextSurface = surface;
        counts.text = event.utf8;
    }

    [[nodiscard]] Action::Types::ActionCallbacks callbacks(CallbackCounts &counts)
    {
        return {
            .userData = &counts,
            .onTriggered = onTriggered,
            .onActivated = onActivated,
            .whileActive = whileActive,
            .onDeactivated = onDeactivated,
            .onValueChanged = onValueChanged,
            .onText = onText,
        };
    }

    [[nodiscard]] bool expectActionActive(
        TestSupport::Context &context,
        const Action::Processor &processor,
        Action::Types::ActionId action,
        bool expected,
        std::string_view description)
    {
        const Action::Types::ActionState *state = processor.state(action);
        return context.expectTrue(description, state != nullptr && state->active == expected);
    }

    [[nodiscard]] Action::Types::Binding::Definition chordBinding(
        std::string_view actionKey,
        std::span<const Action::Types::Binding::ControlSelector> controls,
        Action::Types::Binding::Gesture gesture = Action::Types::Binding::Press{})
    {
        Action::Types::Binding::Chord chord{};
        chord.controls.assign(controls.begin(), controls.end());
        chord.gesture = gesture;
        return {
            .actionKey = std::string(actionKey),
            .source = std::move(chord),
        };
    }

    [[nodiscard]] Action::Types::Binding::Value valueBinding(
        Action::Types::Binding::ControlSelector control,
        std::uint8_t component = 0,
        Action::Types::ActionComponent target = Action::Types::ActionComponent::Scalar,
        Action::Types::Binding::ValueSettings settings = {})
    {
        return {
            .control = std::move(control),
            .sourceComponent = component,
            .target = target,
            .settings = settings,
        };
    }

    [[nodiscard]] Action::MapDefinition baseDefinition(std::vector<Action::ActionDefinition> actions)
    {
        // Most focused tests exercise the default Gameplay context.
        for(Action::ActionDefinition &action : actions)
        {
            if(action.contexts.empty())
            {
                action.contexts = {"gameplay"};
            }
        }

        return {
            .contexts =
                {{.key = "gameplay", .label = "Gameplay", .activeByDefault = true},
                 {.key = "menu", .label = "Menu", .priority = 10, .mode = Action::Types::ContextMode::Exclusive}},
            .actions = std::move(actions),
        };
    }

    void testControlNames(TestSupport::Context &context)
    {
        using Selector = Action::Types::Binding::ControlSelector;
        namespace Standard = Input::Standard;
        const auto name = [](Input::Types::StandardId id)
        {
            return Action::controlsToString(std::array{Selector{id}});
        };
        static_cast<void>(context.expectEq("Action spells punctuation", std::string{"Minus"}, name(Standard::Key::Minus)));
        static_cast<void>(context.expectEq("Action uses Keypad labels", std::string{"Keypad 0"}, name(Standard::Key::Keypad0)));
        static_cast<void>(context.expectEq("Action names the menu key", std::string{"Menu"}, name(Standard::Key::Application)));
        static_cast<void>(context.expectEq("Action prefixes mouse controls", std::string{"Mouse Button 6"}, name(Standard::Mouse::Button6)));
        static_cast<void>(context.expectEq(
            "Action preserves miscellaneous button label",
            std::string{"Gamepad Miscellaneous Button"},
            name(Standard::Gamepad::Miscellaneous)));
        static_cast<void>(context.expectEq(
            "Action retains unknown keyboard fallback",
            std::string{"Key 0x68"},
            name({Input::Types::StandardDomain::Keyboard, 0x68})));
    }

    void testSelectors(TestSupport::Context &context);
    void testProfiles(TestSupport::Context &context);
    void testGesturesAndContexts(TestSupport::Context &context);
    void testDescriptorRefreshKeepsHeldControls(TestSupport::Context &context);
    void testUnknownInputBaseline(TestSupport::Context &context);
    void testProfileApplyDuringContextChange(TestSupport::Context &context);
    void testGestureTiming(TestSupport::Context &context);
    void testThresholdHysteresis(TestSupport::Context &context);
    void testChordResolution(TestSupport::Context &context);
    void testCrossDeviceChordResolution(TestSupport::Context &context);
    void testValuesAndText(TestSupport::Context &context);
    void testAbsoluteStateResynchronization(TestSupport::Context &context);
    void testNumericMappingLimits(TestSupport::Context &context);
    void testBindingCapture(TestSupport::Context &context);
    void testBindingSession(TestSupport::Context &context);
    void testGenericBindingScope(TestSupport::Context &context);
    void testUpdateScopes(TestSupport::Context &context);

#include "validation/tests/action/action_selectors_test.inl"
#include "validation/tests/action/action_profile_test.inl"
// Gesture and state behavior
#include "validation/tests/action/action_gesture_test.inl"

// Chord selection and shadowing
#include "validation/tests/action/action_chord_test.inl"

// Numeric and text values
#include "validation/tests/action/action_value_test.inl"
#include "validation/tests/action/action_capture_test.inl"
#include "validation/tests/action/action_scope_test.inl"
} // namespace

namespace GameWIP::Test
{
    int runActionTests(const ActionTestOptions &options)
    {
        const TestSupport::Types::Reporting::Options reportOptions = GameWIP::Test::Internal::RunnerHelpers::makeReportingOptions(options);
        TestSupport::Runner runner(reportOptions);

        runner.runSuite("Control names", testControlNames);
        runner.runSuite("Input selectors", testSelectors);
        runner.runSuite("Action maps and profiles", testProfiles);
        runner.runSuite("Gestures and contexts", testGesturesAndContexts);
        runner.runSuite("Descriptor refresh", testDescriptorRefreshKeepsHeldControls);
        runner.runSuite("Unknown input baselines", testUnknownInputBaseline);
        runner.runSuite("Context callback safety", testProfileApplyDuringContextChange);
        runner.runSuite("Gesture timing", testGestureTiming);
        runner.runSuite("Axis threshold hysteresis", testThresholdHysteresis);
        runner.runSuite("Chord resolution", testChordResolution);
        runner.runSuite("Cross-device chord resolution", testCrossDeviceChordResolution);
        runner.runSuite("Values and text", testValuesAndText);
        runner.runSuite("Absolute state resynchronization", testAbsoluteStateResynchronization);
        runner.runSuite("Numeric mapping limits", testNumericMappingLimits);
        runner.runSuite("Binding capture", testBindingCapture);
        runner.runSuite("Binding session", testBindingSession);
        runner.runSuite("Generic binding device scope", testGenericBindingScope);
        runner.runSuite("Window input scopes", testUpdateScopes);

        const TestSupport::Types::Reporting::Summary result = runner.result();
        runner.summary(std::format("Action checks passed={} failed={} skipped={}", result.passed, result.failed, result.skipped));
        return GameWIP::Test::Internal::RunnerHelpers::finalizeRunner(runner);
    }
} // namespace GameWIP::Test
