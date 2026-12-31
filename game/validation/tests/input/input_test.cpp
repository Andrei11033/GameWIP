/// @file input_test.cpp
/// @brief Deterministic portable Input behavior tests.

#include "validation/tests/input/input_test.h"
#include "validation/tests/input/input_configuration.h"
#include "validation/tests/input/decoder_group_test.h"
#include "validation/tests/input/decoder_feature_test.h"
#include "validation/tests/input/decoder_failure_test.h"
#include "validation/tests/input/decoder_metadata_test.h"
#include "validation/tests/input/decoder_visibility_test.h"
#include "validation/tests/input/platform.h"

#include "input/input.h"
#include "input/synthetic.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"

#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>
#include <variant>

namespace
{
    namespace Input = GameWIP::Input;
    namespace InputTest = GameWIP::Test::InputTests;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    /// ------------------------------------------------------------
    /// Standard control names
    /// ------------------------------------------------------------

    void testStandardControlNames(TestSupport::Context &context)
    {
        namespace Standard = Input::Standard;
        using Domain = Input::Types::StandardDomain;
        static_cast<void>(context.expectEq("letter name", std::string_view{"Z"}, Standard::controlName(Standard::Key::Z)));
        static_cast<void>(context.expectEq("punctuation name", std::string_view{"-"}, Standard::controlName(Standard::Key::Minus)));
        static_cast<void>(context.expectEq("function key name", std::string_view{"F12"}, Standard::controlName(Standard::Key::F12)));
        static_cast<void>(context.expectEq("keypad name", std::string_view{"Numpad 0"}, Standard::controlName(Standard::Key::Keypad0)));
        static_cast<void>(context.expectEq("mouse name", std::string_view{"Button16"}, Standard::controlName(Standard::Mouse::Button16)));
        static_cast<void>(context.expectEq("gamepad name", std::string_view{"South"}, Standard::controlName(Standard::Gamepad::South)));
        static_cast<void>(context.expectEq("sensor name", std::string_view{"Orientation"}, Standard::controlName(Standard::Sensor::Orientation)));
        static_cast<void>(context.expectTrue("unknown key has no shared label", Standard::controlName({Domain::Keyboard, 0x64}).empty()));
        static_cast<void>(context.expectTrue("generic names use their own API", Standard::controlName(Standard::Generic::axis(1)).empty()));
    }

    /// ------------------------------------------------------------
    /// Typed value components
    /// ------------------------------------------------------------

    void testValueComponents(TestSupport::Context &context)
    {
        using namespace Input::Types;
        const Value scalar{std::uint64_t{9007199254740993ULL}};
        const auto unsignedComponent = Input::Values::component(scalar, 0);
        static_cast<void>(context.expectTrue(
            "component retains the full unsigned scalar",
            unsignedComponent == std::optional<Scalar>{Scalar{std::uint64_t{9007199254740993ULL}}}));
        static_cast<void>(context.expectFalse("scalar has no second component", Input::Values::component(scalar, 1).has_value()));
        static_cast<void>(context.expectFalse("Boolean is not numeric", Input::Values::component(Value{true}, 0).has_value()));
        static_cast<void>(context.expectFalse("empty value is not numeric", Input::Values::component(Value{}, 0).has_value()));

        const Value vector{Vector3I64{-5, 6, 7}};
        static_cast<void>(context.expectTrue(
            "vector preserves component type and order",
            Input::Values::component(vector, 1) == std::optional<Scalar>{Scalar{std::int64_t{6}}}));
        static_cast<void>(context.expectFalse("vector rejects out-of-range index", Input::Values::component(vector, 3).has_value()));
        const Value rotation{QuaternionF32{1.0F, 2.0F, 3.0F, 4.0F}};
        static_cast<void>(context.expectTrue(
            "quaternion exposes its fourth component",
            Input::Values::component(rotation, 3) == std::optional<Scalar>{Scalar{4.0F}}));

        Spatial spatial{.position = {1.0, 2.0, 3.0}, .orientation = {4.0, 5.0, 6.0, 7.0}, .positionValid = true};
        static_cast<void>(context.expectTrue(
            "valid spatial position is available",
            Input::Values::component(Value{spatial}, 2) == std::optional<Scalar>{Scalar{3.0}}));
        static_cast<void>(context.expectFalse("invalid orientation is unavailable", Input::Values::component(Value{spatial}, 3).has_value()));
        spatial.positionValid = false;
        spatial.orientationValid = true;
        static_cast<void>(context.expectFalse("invalid position is unavailable", Input::Values::component(Value{spatial}, 0).has_value()));
        static_cast<void>(context.expectTrue(
            "valid spatial orientation follows position",
            Input::Values::component(Value{spatial}, 6) == std::optional<Scalar>{Scalar{7.0}}));
        static_cast<void>(context.expectFalse("spatial rejects out-of-range index", Input::Values::component(Value{spatial}, 7).has_value()));
    }

    /// ------------------------------------------------------------
    /// Portable session and synthetic input
    /// ------------------------------------------------------------

    /// @brief Verifies the owner-thread-affine System lifecycle and closed-state contract.
    void testSystemLifecycle(TestSupport::Context &context)
    {
        Input::System input;
        Input::Types::Frame frame;

        static_cast<void>(context.expectFalse("new Input system is closed", input.isOpen()));
        static_cast<void>(context.expectEq("capture on closed system reports NotOpen", Status::Code::NotOpen, input.capture(frame).status().code()));

        static_cast<void>(context.expectTrue("Input system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()));
        static_cast<void>(context.expectTrue("opened Input system reports open", input.isOpen()));
        const auto backendFailures = input.backendFailures();
        static_cast<void>(context.expectTrue("backend failures are queryable", backendFailures.ok()));
        static_cast<void>(
            context.expectTrue("a clean Input session has no backend failures", backendFailures.ok() && backendFailures.value().empty()));
        static_cast<void>(context.expectEq("second open reports AlreadyOpen", Status::Code::AlreadyOpen, input.open().status().code()));
        static_cast<void>(context.expectTrue("Input system closes", input.close().ok()));
        static_cast<void>(context.expectFalse("closed Input system reports closed", input.isOpen()));
        static_cast<void>(context.expectTrue("closing an already closed system succeeds", input.close().ok()));
    }

    /// @brief Verifies synthetic discovery, values, transitions, text, and removal.
    void testSyntheticSource(TestSupport::Context &context)
    {
        Input::System input;
        if(!context.expectTrue("synthetic system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }
        Input::Synthetic::Source source;
        if(!context.expectTrue("synthetic source attaches", source.attach(input).ok()))
        {
            return;
        }
        const Input::Types::SyntheticDeviceDescription description{
            .name = "Synthetic Test Device",
            .persistentKey = "test:synthetic-device",
            .elements =
                {
                    {
                        .name = "Test Button",
                        .persistentKey = "button",
                        .identity = {.standard = Input::Standard::Key::A},
                        .kind = Input::Types::ValueKind::Boolean,
                        .reporting = Input::Types::ReportingMode::Absolute,
                    },
                    {
                        .name = "Test Axis",
                        .persistentKey = "axis",
                        .kind = Input::Types::ValueKind::Float32,
                        .reporting = Input::Types::ReportingMode::Relative,
                    },
                },
        };

        // Add the device and resolve its standard and persistent controls.
        const auto addDeviceResult = source.addDevice(description);
        if(!context.expectTrue("synthetic device is added", addDeviceResult.ok()))
        {
            return;
        }
        const Input::Types::DeviceId device = addDeviceResult.value();

        const auto devicesResult = input.devices();
        if(!context.expectTrue("synthetic devices are queryable", devicesResult.ok()))
        {
            return;
        }
        const std::span<const Input::Types::DeviceInfo> devices = devicesResult.value();
        const Input::Types::DeviceInfo *deviceInfo = Input::Query::findDevice(devices, device);
        if(!context.expectTrue("synthetic device is discoverable", deviceInfo != nullptr))
        {
            return;
        }
        static_cast<void>(context.expectEq("synthetic device has virtual origin", Input::Types::DeviceOrigin::Virtual, deviceInfo->origin));
        static_cast<void>(context.expectEq("synthetic device exposes both elements", std::size_t{2}, deviceInfo->elements.size()));

        const auto button = Input::Query::findStandard(devices, Input::Standard::Key::A, device);
        if(!button.has_value())
        {
            static_cast<void>(context.expectTrue("standard button lookup resolves", false));
            return;
        }
        static_cast<void>(context.expectTrue("standard button lookup resolves", true));

        const Input::Types::ElementInfo *axisInfo = Input::Query::findElementByPersistentKey(devices, "axis", device);
        if(!context.expectTrue("persistent axis lookup resolves", axisInfo != nullptr))
        {
            return;
        }
        const Input::Types::ElementId axis = axisInfo->id;

        Input::Types::Frame frame;
        const auto connectedCapture = input.capture(frame);
        if(!context.expectTrue("initial synthetic capture succeeds", connectedCapture.ok()))
        {
            return;
        }

        bool connectedEvent = false;
        for(const Input::Types::Event &event : frame.events())
        {
            if(event.kind != Input::Types::EventKind::DeviceConnected)
            {
                continue;
            }

            const auto *deviceEvent = std::get_if<Input::Types::DeviceEvent>(&event.data);
            connectedEvent = deviceEvent != nullptr && deviceEvent->id == device;
        }

        static_cast<void>(context.expectTrue("device connection event is published", connectedEvent));

        // Publish button transitions and accumulate relative movement.
        const Input::Types::ElementId buttonElement = button.value();
        static_cast<void>(context.expectTrue("button value publishes", source.setAbsoluteValue(buttonElement, Input::Types::Value{true}).ok()));
        static_cast<void>(context.expectTrue("first relative delta publishes", source.addRelativeDelta(axis, Input::Types::Value{1.25F}).ok()));
        static_cast<void>(context.expectTrue("second relative delta publishes", source.addRelativeDelta(axis, Input::Types::Value{2.75F}).ok()));

        const auto pressedCapture = input.capture(frame);
        if(!context.expectTrue("pressed synthetic capture succeeds", pressedCapture.ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("button is down", frame.isDown(buttonElement)));
        static_cast<void>(context.expectTrue("button was pressed", frame.wasPressed(buttonElement)));
        static_cast<void>(context.expectEq("button press count is one", std::uint32_t{1}, frame.pressCount(buttonElement)));

        const float *axisValue = std::get_if<float>(frame.value(axis));
        static_cast<void>(context.expectTrue("relative deltas accumulate", axisValue != nullptr && *axisValue == 4.0F));

        static_cast<void>(context.expectTrue("button release publishes", source.setAbsoluteValue(buttonElement, Input::Types::Value{false}).ok()));
        static_cast<void>(context.expectTrue("negative relative delta publishes", source.addRelativeDelta(axis, Input::Types::Value{-1.5F}).ok()));

        const auto releasedCapture = input.capture(frame);
        if(!context.expectTrue("released synthetic capture succeeds", releasedCapture.ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("button is released", !frame.isDown(buttonElement)));
        static_cast<void>(context.expectTrue("button was released", frame.wasReleased(buttonElement)));
        static_cast<void>(context.expectTrue("button release is a generic value change", frame.wasChanged(buttonElement)));
        static_cast<void>(context.expectEq("button records one generic value change", std::uint32_t{1}, frame.changeCount(buttonElement)));
        static_cast<void>(context.expectFalse("boolean button has no numeric component change", frame.wasChanged({buttonElement, 0})));
        static_cast<void>(context.expectFalse("boolean button has no numeric component delta", frame.componentDelta({buttonElement, 0}).has_value()));

        axisValue = std::get_if<float>(frame.value(axis));
        static_cast<void>(context.expectTrue("relative value resets for the next frame", axisValue != nullptr && *axisValue == -1.5F));

        // Reject value types and update modes that do not match each element.
        static_cast<void>(context.expectEq(
            "wrong absolute value type is rejected",
            Status::Code::InvalidArgument,
            source.setAbsoluteValue(buttonElement, Input::Types::Value{1.0F}).status().code()));

        static_cast<void>(context.expectEq(
            "relative update on absolute element is rejected",
            Status::Code::InvalidArgument,
            source.addRelativeDelta(buttonElement, Input::Types::Value{1.0F}).status().code()));

        static_cast<void>(context.expectEq(
            "wrong relative value type is rejected",
            Status::Code::InvalidArgument,
            source.addRelativeDelta(axis, Input::Types::Value{true}).status().code()));

        // Capture committed text and repeat events without a new press.
        static_cast<void>(
            context.expectTrue("synthetic text commit succeeds", source.commitText(Input::Types::SurfaceId{77}, "Synthetic text").ok()));

        const auto textCapture = input.capture(frame);
        if(!context.expectTrue("synthetic text capture succeeds", textCapture.ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("synthetic text is retained", std::string_view{"Synthetic text"}, frame.textUtf8()));

        bool textEvent = false;
        for(const Input::Types::Event &event : frame.events())
        {
            if(event.kind != Input::Types::EventKind::TextCommitted)
            {
                continue;
            }

            const auto *text = std::get_if<Input::Types::TextEvent>(&event.data);
            textEvent = text != nullptr && event.surface == Input::Types::SurfaceId{77} && text->utf8 == "Synthetic text";
        }

        static_cast<void>(context.expectTrue("synthetic text event is published", textEvent));

        static_cast<void>(context.expectTrue("element repeat succeeds", source.repeat(buttonElement).ok()));

        const auto repeatCapture = input.capture(frame);
        if(!context.expectTrue("repeat capture succeeds", repeatCapture.ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("repeat does not create a press transition", std::uint32_t{0}, frame.pressCount(buttonElement)));
        static_cast<void>(context.expectEq("repeat does not create a release transition", std::uint32_t{0}, frame.releaseCount(buttonElement)));

        bool repeatedEvent = false;
        for(const Input::Types::Event &event : frame.sourceEvents())
        {
            if(event.kind != Input::Types::EventKind::ElementRepeated)
            {
                continue;
            }

            const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data);
            repeatedEvent = element != nullptr && element->id == buttonElement;
        }

        static_cast<void>(context.expectTrue("source element repeat event is retained", repeatedEvent));
        static_cast<void>(context.expectFalse("element repeat is not a value change", frame.wasChanged(buttonElement)));
        static_cast<void>(context.expectEq("element repeat does not increment change count", std::uint32_t{0}, frame.changeCount(buttonElement)));

        // Invalidate the button, then remove its device and source.
        static_cast<void>(context.expectTrue("element invalidation succeeds", source.invalidate(buttonElement).ok()));

        const auto invalidationCapture = input.capture(frame);
        if(!context.expectTrue("invalidation capture succeeds", invalidationCapture.ok()))
        {
            return;
        }

        const Input::Types::ElementState *invalidated = frame.state(buttonElement);
        static_cast<void>(context.expectTrue(
            "invalidated element becomes unavailable",
            invalidated != nullptr && invalidated->validity == Input::Types::ValueValidity::Unavailable));

        bool invalidatedEvent = false;
        for(const Input::Types::Event &event : frame.sourceEvents())
        {
            if(event.kind != Input::Types::EventKind::ElementInvalidated)
            {
                continue;
            }

            const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data);
            invalidatedEvent = element != nullptr && element->id == buttonElement;
        }

        static_cast<void>(context.expectTrue("source element invalidation event is retained", invalidatedEvent));

        bool aggregateInvalidationEvent = false;
        for(const Input::Types::Event &event : frame.events())
        {
            if(event.kind != Input::Types::EventKind::ControlInvalidated)
            {
                continue;
            }

            const auto *control = std::get_if<Input::Types::ControlEvent>(&event.data);
            aggregateInvalidationEvent =
                control != nullptr && control->identity.standard == Input::Standard::Key::A && control->previousKnown && !control->active;
        }
        static_cast<void>(context.expectTrue("logical Boolean invalidation is published", aggregateInvalidationEvent));

        static_cast<void>(context.expectTrue("synthetic device removal succeeds", source.removeDevice(device).ok()));

        const auto disconnectedCapture = input.capture(frame);
        if(!context.expectTrue("disconnected synthetic capture succeeds", disconnectedCapture.ok()))
        {
            return;
        }

        bool disconnectedEvent = false;
        for(const Input::Types::Event &event : frame.events())
        {
            if(event.kind != Input::Types::EventKind::DeviceDisconnected)
            {
                continue;
            }

            const auto *deviceEvent = std::get_if<Input::Types::DeviceEvent>(&event.data);
            disconnectedEvent = deviceEvent != nullptr && deviceEvent->id == device;
        }

        static_cast<void>(context.expectTrue("device disconnection event is published", disconnectedEvent));
        static_cast<void>(context.expectTrue("synthetic source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("synthetic system closes", input.close().ok()));
    }

    /// @brief Verifies frame change summaries for absolute and relative numeric controls.
    void testFrameChangeSummaries(TestSupport::Context &context)
    {
        Input::System input;
        if(!context.expectTrue("summary system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("summary source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription description{
            .name = "Frame Summary Device",
            .persistentKey = "test:frame-summary-device",
            .elements =
                {
                    {
                        .name = "Absolute Axis",
                        .persistentKey = "absolute-axis",
                        .kind = Input::Types::ValueKind::Float32,
                        .reporting = Input::Types::ReportingMode::Absolute,
                    },
                    {
                        .name = "Absolute Stick",
                        .persistentKey = "absolute-stick",
                        .kind = Input::Types::ValueKind::Vector2F32,
                        .reporting = Input::Types::ReportingMode::Absolute,
                    },
                    {
                        .name = "Relative Motion",
                        .persistentKey = "relative-motion",
                        .kind = Input::Types::ValueKind::Vector2F32,
                        .reporting = Input::Types::ReportingMode::Relative,
                    },
                    {
                        .name = "Spatial Pose",
                        .persistentKey = "spatial-pose",
                        .kind = Input::Types::ValueKind::Spatial,
                    },
                },
        };

        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("summary device adds", deviceResult.ok()))
        {
            return;
        }
        const Input::Types::DeviceId device = deviceResult.value();

        const auto devicesResult = input.devices();
        if(!context.expectTrue("summary descriptors query", devicesResult.ok()))
        {
            return;
        }

        const std::span<const Input::Types::DeviceInfo> devices = devicesResult.value();
        const Input::Types::ElementInfo *absoluteInfo = Input::Query::findElementByPersistentKey(devices, "absolute-axis", device);
        const Input::Types::ElementInfo *stickInfo = Input::Query::findElementByPersistentKey(devices, "absolute-stick", device);
        const Input::Types::ElementInfo *relativeInfo = Input::Query::findElementByPersistentKey(devices, "relative-motion", device);
        const Input::Types::ElementInfo *spatialInfo = Input::Query::findElementByPersistentKey(devices, "spatial-pose", device);
        if(absoluteInfo == nullptr || stickInfo == nullptr || relativeInfo == nullptr || spatialInfo == nullptr)
        {
            static_cast<void>(context.expectTrue("summary controls resolve", false));
            return;
        }
        static_cast<void>(context.expectTrue("summary controls resolve", true));

        const Input::Types::ElementId absolute = absoluteInfo->id;
        const Input::Types::ElementId stick = stickInfo->id;
        const Input::Types::ElementId relative = relativeInfo->id;
        const Input::Types::ElementId spatial = spatialInfo->id;
        const Input::Types::ComponentId stickX{stick, 0};
        const Input::Types::ComponentId stickY{stick, 1};
        const Input::Types::ComponentId relativeX{relative, 0};
        Input::Types::Frame frame;

        if(!context.expectTrue("empty summary frame captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("absolute baseline is initially unknown", !frame.componentDelta({absolute, 0}).has_value()));
        static_cast<void>(context.expectTrue("unknown initial sample is not a change", !frame.wasChanged(absolute)));
        static_cast<void>(context.expectEq("unknown initial sample count is zero", std::uint32_t{0}, frame.changeCount(absolute)));

        // Establish known absolute baselines; the first observations are not changes.
        static_cast<void>(context.expectTrue("absolute axis baseline publishes", source.setAbsoluteValue(absolute, 0.25F).ok()));
        static_cast<void>(context.expectTrue(
            "absolute stick baseline publishes",
            source.setAbsoluteValue(stick, Input::Types::Value{Input::Types::Vector2F32{0.0F, 0.0F}}).ok()));
        static_cast<void>(context.expectTrue(
            "spatial baseline publishes",
            source.setAbsoluteValue(spatial, Input::Types::Value{Input::Types::Spatial{.position = {1.0, 2.0, 3.0}, .positionValid = true}}).ok()));
        if(!context.expectTrue("baseline frame captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("first absolute sample has no delta", !frame.componentDelta({absolute, 0}).has_value()));
        static_cast<void>(context.expectEq("first absolute sample is not a change", std::uint32_t{0}, frame.changeCount(absolute)));

        // Identical reports keep a known zero delta without incrementing counts.
        static_cast<void>(context.expectTrue("same absolute axis report publishes", source.setAbsoluteValue(absolute, 0.25F).ok()));
        static_cast<void>(context.expectTrue(
            "same absolute stick report publishes",
            source.setAbsoluteValue(stick, Input::Types::Value{Input::Types::Vector2F32{0.0F, 0.0F}}).ok()));
        if(!context.expectTrue("unchanged frame captures", input.capture(frame).ok()))
        {
            return;
        }
        const auto unchangedDelta = frame.componentDelta({absolute, 0});
        const float *unchangedValue = unchangedDelta.has_value() ? std::get_if<float>(&*unchangedDelta) : nullptr;
        static_cast<void>(context.expectTrue("unchanged absolute delta is zero", unchangedValue != nullptr && *unchangedValue == 0.0F));
        static_cast<void>(context.expectFalse("identical reports are not changes", frame.wasChanged(absolute)));
        static_cast<void>(context.expectEq("identical report count is zero", std::uint32_t{0}, frame.changeCount(absolute)));
        const auto spatialDelta = frame.componentDelta({spatial, 0});
        const double *spatialValue = spatialDelta.has_value() ? std::get_if<double>(&*spatialDelta) : nullptr;
        static_cast<void>(context.expectTrue("unchanged spatial component has zero delta", spatialValue != nullptr && *spatialValue == 0.0));

        // Count both observed transitions even when the axis returns to its starting value.
        static_cast<void>(context.expectTrue("absolute axis moves forward", source.setAbsoluteValue(absolute, 0.5F).ok()));
        static_cast<void>(context.expectTrue("absolute axis returns", source.setAbsoluteValue(absolute, 0.25F).ok()));
        if(!context.expectTrue("net-zero absolute frame captures", input.capture(frame).ok()))
        {
            return;
        }
        const auto netZeroDelta = frame.componentDelta({absolute, 0});
        const float *netZeroValue = netZeroDelta.has_value() ? std::get_if<float>(&*netZeroDelta) : nullptr;
        static_cast<void>(context.expectTrue("absolute net delta is zero", netZeroValue != nullptr && *netZeroValue == 0.0F));
        static_cast<void>(context.expectTrue("absolute axis changed despite net zero", frame.wasChanged(absolute)));
        static_cast<void>(context.expectEq("absolute axis records both changes", std::uint32_t{2}, frame.changeCount(absolute)));
        static_cast<void>(context.expectEq("absolute component records both changes", std::uint32_t{2}, frame.changeCount({absolute, 0})));

        // Track vector components independently while counting element-level reports.
        static_cast<void>(
            context.expectTrue("stick X changes", source.setAbsoluteValue(stick, Input::Types::Value{Input::Types::Vector2F32{1.0F, 0.0F}}).ok()));
        static_cast<void>(
            context.expectTrue("stick Y changes", source.setAbsoluteValue(stick, Input::Types::Value{Input::Types::Vector2F32{1.0F, 2.0F}}).ok()));
        if(!context.expectTrue("vector change frame captures", input.capture(frame).ok()))
        {
            return;
        }
        const auto stickXDelta = frame.componentDelta(stickX);
        const auto stickYDelta = frame.componentDelta(stickY);
        const float *stickXValue = stickXDelta.has_value() ? std::get_if<float>(&*stickXDelta) : nullptr;
        const float *stickYValue = stickYDelta.has_value() ? std::get_if<float>(&*stickYDelta) : nullptr;
        static_cast<void>(context.expectTrue("stick X delta is one", stickXValue != nullptr && *stickXValue == 1.0F));
        static_cast<void>(context.expectTrue("stick Y delta is two", stickYValue != nullptr && *stickYValue == 2.0F));
        static_cast<void>(context.expectEq("stick element records both updates", std::uint32_t{2}, frame.changeCount(stick)));
        static_cast<void>(context.expectEq("stick X records one change", std::uint32_t{1}, frame.changeCount(stickX)));
        static_cast<void>(context.expectEq("stick Y records one change", std::uint32_t{1}, frame.changeCount(stickY)));

        // Relative reports remain deltas and count nonzero movement reports.
        static_cast<void>(context.expectTrue(
            "relative motion advances",
            source.addRelativeDelta(relative, Input::Types::Value{Input::Types::Vector2F32{4.0F, 0.0F}}).ok()));
        static_cast<void>(context.expectTrue(
            "relative motion returns",
            source.addRelativeDelta(relative, Input::Types::Value{Input::Types::Vector2F32{-4.0F, 0.0F}}).ok()));
        if(!context.expectTrue("relative change frame captures", input.capture(frame).ok()))
        {
            return;
        }
        const Input::Types::ElementState *relativeState = frame.state(relative);
        static_cast<void>(context.expectTrue(
            "frame retains relative reporting mode",
            relativeState != nullptr && relativeState->reporting == Input::Types::ReportingMode::Relative));
        const auto relativeDelta = frame.componentDelta(relativeX);
        const float *relativeValue = relativeDelta.has_value() ? std::get_if<float>(&*relativeDelta) : nullptr;
        static_cast<void>(context.expectTrue("relative net delta is zero", relativeValue != nullptr && *relativeValue == 0.0F));
        static_cast<void>(context.expectTrue("relative control changed despite net zero", frame.wasChanged(relativeX)));
        static_cast<void>(context.expectEq("relative control records both reports", std::uint32_t{2}, frame.changeCount(relativeX)));
        static_cast<void>(context.expectEq("relative element records both reports", std::uint32_t{2}, frame.changeCount(relative)));

        static_cast<void>(context.expectTrue(
            "relative motion publishes in the next interval",
            source.addRelativeDelta(relative, Input::Types::Value{Input::Types::Vector2F32{2.0F, 0.0F}}).ok()));
        if(!context.expectTrue("next relative frame captures", input.capture(frame).ok()))
        {
            return;
        }
        const auto nextRelativeDelta = frame.componentDelta(relativeX);
        const float *nextRelativeValue = nextRelativeDelta.has_value() ? std::get_if<float>(&*nextRelativeDelta) : nullptr;
        static_cast<void>(context.expectTrue("relative delta is frame-local", nextRelativeValue != nullptr && *nextRelativeValue == 2.0F));
        static_cast<void>(context.expectTrue("relative control changes in the next frame", frame.wasChanged(relativeX)));
        static_cast<void>(context.expectEq("relative next-frame count is one", std::uint32_t{1}, frame.changeCount(relativeX)));

        static_cast<void>(context.expectTrue("empty relative frame captures", input.capture(frame).ok()));
        const auto emptyRelativeDelta = frame.componentDelta(relativeX);
        const float *emptyRelativeValue = emptyRelativeDelta.has_value() ? std::get_if<float>(&*emptyRelativeDelta) : nullptr;
        static_cast<void>(context.expectTrue("relative delta resets to zero", emptyRelativeValue != nullptr && *emptyRelativeValue == 0.0F));
        static_cast<void>(context.expectFalse("relative control is unchanged in an empty frame", frame.wasChanged(relativeX)));
        static_cast<void>(context.expectEq("empty relative-frame count is zero", std::uint32_t{0}, frame.changeCount(relativeX)));

        static_cast<void>(context.expectTrue("summary source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("summary system closes", input.close().ok()));
    }

    /// @brief Verifies observed summaries remain available when an interval is discontinuous.
    void testDiscontinuousFrameChangeSummaries(TestSupport::Context &context)
    {
        Input::System input;
        Input::Types::Configuration configuration = InputTest::configurationWithoutNativeBackends();
        configuration.eventCapacity = 1;
        if(!context.expectTrue("discontinuous summary system opens", input.open(configuration).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("discontinuous summary source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription description{
            .name = "Discontinuous Summary Device",
            .persistentKey = "test:discontinuous-summary-device",
            .elements = {{
                .name = "Absolute Axis",
                .persistentKey = "absolute-axis",
                .kind = Input::Types::ValueKind::Float32,
                .reporting = Input::Types::ReportingMode::Absolute,
            }},
        };
        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("discontinuous summary device adds", deviceResult.ok()))
        {
            return;
        }

        const auto devicesResult = input.devices();
        if(!context.expectTrue("discontinuous summary descriptors query", devicesResult.ok()))
        {
            return;
        }
        const Input::Types::ElementInfo *axis =
            Input::Query::findElementByPersistentKey(devicesResult.value(), "absolute-axis", deviceResult.value());
        if(!context.expectTrue("discontinuous summary axis resolves", axis != nullptr))
        {
            return;
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("discontinuous summary starts with a capture", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("discontinuous axis baseline publishes", source.setAbsoluteValue(axis->id, 0.1F).ok()));
        if(!context.expectTrue("discontinuous summary baseline captures", input.capture(frame).ok()))
        {
            return;
        }

        static_cast<void>(context.expectTrue("first observed change publishes", source.setAbsoluteValue(axis->id, 0.2F).ok()));
        static_cast<void>(context.expectTrue("dropped change updates state", source.setAbsoluteValue(axis->id, 0.3F).ok()));
        const auto captureResult = input.capture(frame);
        if(!context.expectTrue("discontinuous summary captures", captureResult.ok()))
        {
            return;
        }

        static_cast<void>(context.expectTrue("event loss marks the frame discontinuous", frame.discontinuity()));
        static_cast<void>(context.expectEq("one queued event was dropped", std::uint64_t{1}, frame.droppedEvents()));
        static_cast<void>(context.expectEq("no backend observations were dropped", std::uint64_t{0}, frame.droppedObservations()));
        static_cast<void>(context.expectEq("capture metadata reports event loss", frame.droppedEvents(), captureResult.value().droppedEvents));
        static_cast<void>(
            context.expectEq("capture metadata reports observation loss", frame.droppedObservations(), captureResult.value().droppedObservations));
        static_cast<void>(context.expectEq("only the observed change is counted", std::uint32_t{1}, frame.changeCount({axis->id, 0})));
        const auto delta = frame.componentDelta({axis->id, 0});
        const float *deltaValue = delta.has_value() ? std::get_if<float>(&*delta) : nullptr;
        static_cast<void>(
            context.expectTrue("observed absolute delta remains available", deltaValue != nullptr && std::fabs(*deltaValue - 0.2F) < 0.000001F));

        static_cast<void>(context.expectTrue("discontinuous source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("discontinuous system closes", input.close().ok()));
    }

    /// @brief Verifies compact aggregate frame queries work without source-detail capture.
    void testCompactFrameQueries(TestSupport::Context &context)
    {
        Input::System input;
        if(!context.expectTrue("compact query system opens", input.open(InputTest::configurationWithoutNativeBackends(false)).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("compact query source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription description{
            .name = "Compact Query Device",
            .persistentKey = "test:compact-query-device",
            .elements =
                {
                    {
                        .name = "Action Button",
                        .persistentKey = "action-button",
                        .identity = {.standard = Input::Standard::Key::A},
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                    {
                        .name = "Action Axis",
                        .persistentKey = "action-axis",
                        .identity = {.standard = Input::Standard::Gamepad::LeftTrigger},
                        .kind = Input::Types::ValueKind::Float32,
                    },
                },
        };
        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("compact query device adds", deviceResult.ok()))
        {
            return;
        }

        const auto devicesResult = input.devices();
        if(!context.expectTrue("compact query descriptors resolve", devicesResult.ok()))
        {
            return;
        }
        const Input::Types::ElementInfo *button =
            Input::Query::findElementByPersistentKey(devicesResult.value(), "action-button", deviceResult.value());
        const Input::Types::ElementInfo *axis = Input::Query::findElementByPersistentKey(devicesResult.value(), "action-axis", deviceResult.value());
        if(!context.expectTrue("compact query controls resolve", button != nullptr && axis != nullptr))
        {
            return;
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("compact baseline capture succeeds", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("compact frame omits source states", frame.states().empty()));
        static_cast<void>(context.expectTrue("compact frame omits source observations", frame.sourceEvents().empty()));
        static_cast<void>(context.expectTrue("compact device snapshot contains the device", frame.findDeviceState(deviceResult.value()) != nullptr));
        static_cast<void>(context.expectEq("compact frame contains two logical states", std::size_t{2}, frame.controlStates().size()));

        std::size_t deviceControlCount = 0;
        for(const Input::Types::ControlState &state : frame.controlStates(deviceResult.value()))
        {
            static_cast<void>(state);
            ++deviceControlCount;
        }
        static_cast<void>(context.expectEq("device-filtered view contains both controls", std::size_t{2}, deviceControlCount));
        static_cast<void>(context.expectTrue(
            "device control lookup finds the button",
            frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Key::A}) != nullptr));

        static_cast<void>(context.expectTrue("compact button report succeeds", source.setAbsoluteValue(button->id, true).ok()));
        static_cast<void>(context.expectTrue("compact axis report succeeds", source.setAbsoluteValue(axis->id, 0.75F).ok()));
        if(!context.expectTrue("compact update capture succeeds", input.capture(frame).ok()))
        {
            return;
        }

        static_cast<void>(context.expectTrue("compact frame still omits source states", frame.states().empty()));
        static_cast<void>(context.expectTrue("compact button is down", frame.isDown(deviceResult.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue("compact button press is visible", frame.wasPressed(deviceResult.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue("compact global press is visible", frame.wasPressed(Input::Standard::Key::A)));
        const Input::Types::ControlState *buttonState = frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Key::A});
        static_cast<void>(context.expectEq(
            "captured control state includes event-derived press count",
            std::uint32_t{1},
            buttonState == nullptr ? std::uint32_t{0} : buttonState->pressCount));
        const Input::Types::ControlState *axisState =
            frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Gamepad::LeftTrigger});
        static_cast<void>(
            context.expectTrue("compact axis state is available", axisState != nullptr && axisState->value == Input::Types::Value{0.75F}));

        static_cast<void>(context.expectTrue("compact source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("compact system closes", input.close().ok()));
    }

    /// @brief Verifies event-only frames retain device inventory and Boolean transition queries.
    void testEventOnlyFrameQueries(TestSupport::Context &context)
    {
        Input::Types::Configuration configuration{};
        configuration.enabledBackends.emplace();
        Input::System input;
        if(!context.expectFalse("control-state snapshots are disabled by default", configuration.captureControlStates))
        {
            return;
        }
        if(!context.expectTrue("device inventory is enabled by default", configuration.captureDeviceStates))
        {
            return;
        }
        if(!context.expectTrue("event-only system opens", input.open(configuration).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("event-only source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription description{
            .name = "Event-Only Device",
            .persistentKey = "test:event-only-device",
            .elements = {{
                .name = "Action Button",
                .persistentKey = "action-button",
                .identity = {.standard = Input::Standard::Key::A},
                .kind = Input::Types::ValueKind::Boolean,
            }},
        };
        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("event-only device adds", deviceResult.ok()))
        {
            return;
        }

        const auto devicesResult = input.devices();
        if(!context.expectTrue("event-only descriptors resolve", devicesResult.ok()))
        {
            return;
        }
        const Input::Types::ElementInfo *button =
            Input::Query::findElementByPersistentKey(devicesResult.value(), "action-button", deviceResult.value());
        if(!context.expectTrue("event-only button resolves", button != nullptr))
        {
            return;
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("event-only baseline captures", input.capture(frame).ok()))
        {
            return;
        }
        const Input::Types::DeviceState *deviceState = frame.findDeviceState(deviceResult.value());
        static_cast<void>(context.expectTrue("device inventory is captured by default", deviceState != nullptr && deviceState->connected));
        static_cast<void>(context.expectTrue("control-state snapshot is omitted by default", frame.controlStates().empty()));
        static_cast<void>(context.expectTrue(
            "control-state lookup is absent without its snapshot",
            frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Key::A}) == nullptr));

        static_cast<void>(context.expectTrue("event-only button press reports", source.setAbsoluteValue(button->id, true).ok()));
        if(!context.expectTrue("event-only press captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq(
            "event-only frame contains one press event",
            std::uint32_t{1},
            frame.pressCount(deviceResult.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue("event-only press query uses logical events", frame.wasPressed(Input::Standard::Key::A)));
        static_cast<void>(
            context.expectTrue("event-only held-state query needs a snapshot", !frame.isDown(deviceResult.value(), Input::Standard::Key::A)));

        static_cast<void>(context.expectTrue("event-only button release reports", source.setAbsoluteValue(button->id, false).ok()));
        if(!context.expectTrue("event-only release captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq(
            "event-only frame contains one release event",
            std::uint32_t{1},
            frame.releaseCount(deviceResult.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue("event-only release query uses logical events", frame.wasReleased(Input::Standard::Key::A)));

        static_cast<void>(context.expectTrue("event-only source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("event-only system closes", input.close().ok()));
    }

    /// @brief Keeps device-local generic identities scoped to their logical device.
    void testGenericControlsStayDeviceLocal(TestSupport::Context &context)
    {
        Input::System input;
        if(!context.expectTrue("generic identity system opens", input.open(InputTest::configurationWithoutNativeBackends(false, true)).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("generic identity source attaches", source.attach(input).ok()))
        {
            return;
        }

        constexpr Input::Types::StandardId genericButton = Input::Standard::Generic::button(1);
        const Input::Types::SyntheticDeviceDescription firstDescription{
            .name = "Generic Controller One",
            .persistentKey = "test:generic-controller-one",
            .elements =
                {{.name = "Button 1",
                  .persistentKey = "generic-button-one",
                  .identity = {.standard = genericButton, .hid = Input::Types::HidControlId{.usagePage = 9, .usage = 1}},
                  .categories = Input::Types::ControlCategory::Button,
                  .kind = Input::Types::ValueKind::Boolean}},
        };
        const Input::Types::SyntheticDeviceDescription secondDescription{
            .name = "Generic Controller Two",
            .persistentKey = "test:generic-controller-two",
            .elements =
                {{.name = "Button 1",
                  .persistentKey = "generic-button-two",
                  .identity = {.standard = genericButton, .hid = Input::Types::HidControlId{.usagePage = 9, .usage = 2}},
                  .categories = Input::Types::ControlCategory::Button,
                  .kind = Input::Types::ValueKind::Boolean}},
        };
        const auto firstDevice = source.addDevice(firstDescription);
        const auto secondDevice = source.addDevice(secondDescription);
        if(!context.expectTrue("both generic devices register", firstDevice.ok() && secondDevice.ok()))
        {
            return;
        }

        const auto firstElement = source.findElement(firstDevice.value(), "generic-button-one");
        const auto secondElement = source.findElement(secondDevice.value(), "generic-button-two");
        if(!context.expectTrue("generic controls resolve", firstElement.ok() && secondElement.ok()))
        {
            return;
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("generic baseline captures", input.capture(frame).ok()))
        {
            return;
        }

        static_cast<void>(context.expectTrue("first generic control presses", source.setAbsoluteValue(firstElement.value(), true).ok()));
        static_cast<void>(context.expectTrue("second generic control presses", source.setAbsoluteValue(secondElement.value(), true).ok()));
        if(!context.expectTrue("generic presses capture", input.capture(frame).ok()))
        {
            return;
        }

        static_cast<void>(context.expectTrue("first device query finds its generic control", frame.isDown(firstDevice.value(), genericButton)));
        static_cast<void>(context.expectTrue("second device query finds its generic control", frame.isDown(secondDevice.value(), genericButton)));
        static_cast<void>(context.expectFalse("generic held state has no cross-device query", frame.isDown(genericButton)));
        static_cast<void>(context.expectFalse(
            "generic identity with HID detail still requires a device",
            frame.isDown(Input::Types::ControlIdentity{.standard = genericButton, .hid = Input::Types::HidControlId{.usagePage = 9, .usage = 1}})));
        static_cast<void>(
            context.expectEq("generic press count is device-scoped", std::uint32_t{1}, frame.pressCount(firstDevice.value(), genericButton)));
        static_cast<void>(context.expectEq("generic press count has no global rollup", std::uint32_t{0}, frame.pressCount(genericButton)));

        static_cast<void>(context.expectTrue("first generic control releases", source.setAbsoluteValue(firstElement.value(), false).ok()));
        if(!context.expectTrue("first generic release captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectFalse("first device release is scoped", frame.isDown(firstDevice.value(), genericButton)));
        static_cast<void>(context.expectTrue("other device remains active", frame.isDown(secondDevice.value(), genericButton)));

        static_cast<void>(context.expectTrue("generic source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("generic identity system closes", input.close().ok()));
    }

    /// @brief Aggregates semantic StandardId queries across logical devices while preserving device queries.
    void testStandardQueriesAcrossDevices(TestSupport::Context &context)
    {
        Input::System input;
        if(!context.expectTrue("standard aggregation system opens", input.open(InputTest::configurationWithoutNativeBackends(false, true)).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("standard aggregation source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription firstDescription{
            .name = "Keyboard One",
            .persistentKey = "test:standard-keyboard-one",
            .elements =
                {{.name = "A",
                  .persistentKey = "standard-key-a-one",
                  .identity = {.standard = Input::Standard::Key::A},
                  .kind = Input::Types::ValueKind::Boolean}},
        };
        const Input::Types::SyntheticDeviceDescription secondDescription{
            .name = "Keyboard Two",
            .persistentKey = "test:standard-keyboard-two",
            .elements =
                {{.name = "A",
                  .persistentKey = "standard-key-a-two",
                  .identity = {.standard = Input::Standard::Key::A},
                  .kind = Input::Types::ValueKind::Boolean}},
        };
        const auto firstDevice = source.addDevice(firstDescription);
        const auto secondDevice = source.addDevice(secondDescription);
        if(!context.expectTrue("both standard devices register", firstDevice.ok() && secondDevice.ok()))
        {
            return;
        }

        const auto firstElement = source.findElement(firstDevice.value(), "standard-key-a-one");
        const auto secondElement = source.findElement(secondDevice.value(), "standard-key-a-two");
        if(!context.expectTrue("both standard controls resolve", firstElement.ok() && secondElement.ok()))
        {
            return;
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("standard aggregation baseline captures", input.capture(frame).ok()))
        {
            return;
        }

        static_cast<void>(context.expectTrue("first standard control presses", source.setAbsoluteValue(firstElement.value(), true).ok()));
        static_cast<void>(context.expectTrue("second standard control presses", source.setAbsoluteValue(secondElement.value(), true).ok()));
        if(!context.expectTrue("standard presses capture", input.capture(frame).ok()))
        {
            return;
        }

        static_cast<void>(context.expectTrue("global standard query sees either device", frame.isDown(Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue("first device query stays available", frame.isDown(firstDevice.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue("second device query stays available", frame.isDown(secondDevice.value(), Input::Standard::Key::A)));
        static_cast<void>(
            context.expectEq("global standard count includes both devices", std::uint32_t{2}, frame.pressCount(Input::Standard::Key::A)));

        static_cast<void>(context.expectTrue("first standard control releases", source.setAbsoluteValue(firstElement.value(), false).ok()));
        if(!context.expectTrue("first standard release captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("global query remains active on second device", frame.isDown(Input::Standard::Key::A)));
        static_cast<void>(context.expectFalse("first device query reports its release", frame.isDown(firstDevice.value(), Input::Standard::Key::A)));
        static_cast<void>(context.expectTrue("second device query remains active", frame.isDown(secondDevice.value(), Input::Standard::Key::A)));
        static_cast<void>(
            context.expectEq("global release count identifies one device edge", std::uint32_t{1}, frame.releaseCount(Input::Standard::Key::A)));

        static_cast<void>(source.detach());
        static_cast<void>(input.close());
    }

    /// @brief Verifies logical numeric events preserve report sequence across identity-sorted controls.
    void testLogicalNumericEventSequence(TestSupport::Context &context)
    {
        Input::System input;
        if(!context.expectTrue("numeric sequence system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("numeric sequence source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription description{
            .name = "Numeric Sequence Device",
            .persistentKey = "test:numeric-sequence-device",
            .elements =
                {
                    {
                        .name = "Right Trigger",
                        .persistentKey = "right-trigger",
                        .identity = {.standard = Input::Standard::Gamepad::RightTrigger},
                        .kind = Input::Types::ValueKind::Float32,
                    },
                    {
                        .name = "Left Trigger",
                        .persistentKey = "left-trigger",
                        .identity = {.standard = Input::Standard::Gamepad::LeftTrigger},
                        .kind = Input::Types::ValueKind::Float32,
                    },
                },
        };
        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("numeric sequence device adds", deviceResult.ok()))
        {
            return;
        }

        const auto devicesResult = input.devices();
        if(!context.expectTrue("numeric sequence descriptors resolve", devicesResult.ok()))
        {
            return;
        }
        const Input::Types::ElementInfo *rightTrigger =
            Input::Query::findElementByPersistentKey(devicesResult.value(), "right-trigger", deviceResult.value());
        const Input::Types::ElementInfo *leftTrigger =
            Input::Query::findElementByPersistentKey(devicesResult.value(), "left-trigger", deviceResult.value());
        if(!context.expectTrue("numeric sequence controls resolve", rightTrigger != nullptr && leftTrigger != nullptr))
        {
            return;
        }

        Input::Types::Frame frame;
        static_cast<void>(context.expectTrue("right trigger baseline publishes", source.setAbsoluteValue(rightTrigger->id, 0.25F).ok()));
        static_cast<void>(context.expectTrue("left trigger baseline publishes", source.setAbsoluteValue(leftTrigger->id, 0.25F).ok()));
        if(!context.expectTrue("numeric sequence baseline captures", input.capture(frame).ok()))
        {
            return;
        }

        // Report the higher-sorting identity first so output order must follow event sequence, not group order.
        static_cast<void>(context.expectTrue("right trigger update publishes", source.setAbsoluteValue(rightTrigger->id, 0.5F).ok()));
        static_cast<void>(context.expectTrue("left trigger update publishes", source.setAbsoluteValue(leftTrigger->id, 0.75F).ok()));
        if(!context.expectTrue("numeric sequence update captures", input.capture(frame).ok()))
        {
            return;
        }

        std::uint64_t previousSequence = 0;
        std::size_t numericEventCount = 0;
        bool firstEventIsRightTrigger = false;
        bool sequencesAreOrdered = true;
        for(const Input::Types::Event &event : frame.events())
        {
            const auto *valueEvent = std::get_if<Input::Types::ControlValueEvent>(&event.data);
            if(valueEvent == nullptr)
            {
                continue;
            }

            if(numericEventCount == 0)
            {
                firstEventIsRightTrigger = valueEvent->identity.standard == Input::Standard::Gamepad::RightTrigger;
            }
            sequencesAreOrdered &= event.sequence >= previousSequence;
            previousSequence = event.sequence;
            ++numericEventCount;
        }

        static_cast<void>(context.expectEq("both identified numeric controls publish once", std::size_t{2}, numericEventCount));
        static_cast<void>(context.expectTrue("numeric events retain backend report order", firstEventIsRightTrigger && sequencesAreOrdered));
        static_cast<void>(context.expectTrue("numeric sequence source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("numeric sequence system closes", input.close().ok()));
    }

    /// @brief Verifies logical frames publish normalized values and opt-in details preserve exact source values.
    void testLogicalFrameNormalization(TestSupport::Context &context)
    {
        Input::System input;
        if(!context.expectTrue("normalization system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("normalization source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription
            description{
                .name = "Normalization Test Device",
                .persistentKey = "test:normalization-device",
                .elements =
                    {
                        {
                            .name = "Unipolar",
                            .persistentKey = "unipolar",
                            .identity = {.standard = Input::Standard::Gamepad::LeftTrigger},
                            .kind = Input::Types::ValueKind::Float32,
                            .components = {{
                                .index = 0,
                                .name = "Value",
                                .numeric =
                                    {
                                        .nativeStorage = Input::Types::NumericStorage::Float32,
                                        .normalization = Input::Types::NormalizationMode::Unipolar,
                                        .minimum = Input::Types::Scalar{0.0F},
                                        .maximum = Input::Types::Scalar{255.0F},
                                        .unit = Input::Types::Unit::Count,
                                    },
                            }},
                        },
                        {
                            .name = "Bipolar",
                            .persistentKey = "bipolar",
                            .identity = {.standard = Input::Standard::Gamepad::RightTrigger},
                            .kind = Input::Types::ValueKind::SignedInteger,
                            .components = {{
                                .index = 0,
                                .name = "Value",
                                .numeric =
                                    {
                                        .nativeStorage = Input::Types::NumericStorage::Signed32,
                                        .normalization = Input::Types::NormalizationMode::Bipolar,
                                        .minimum = Input::Types::Scalar{std::int64_t{-100}},
                                        .maximum = Input::Types::Scalar{std::int64_t{300}},
                                        .neutral = Input::Types::Scalar{std::int64_t{50}},
                                        .unit = Input::Types::Unit::Count,
                                    },
                            }},
                        },
                        {
                            .name = "Physical Sensor",
                            .persistentKey = "physical-sensor",
                            .kind = Input::Types::ValueKind::Float32,
                            .components =
                                {
                                    {
                                        .index = 0,
                                        .name = "Value",
                                        .numeric =
                                            {
                                                .nativeStorage = Input::Types::NumericStorage::Float32,
                                                .normalization = Input::Types::NormalizationMode::Unipolar,
                                                .minimum = Input::Types::Scalar{0.0F},
                                                .maximum = Input::Types::Scalar{10.0F},
                                                .unit = Input::Types::Unit::Metre,
                                            },
                                    }},
                        },
                        {
                            .name = "Relative Count",
                            .persistentKey = "relative-count",
                            .kind = Input::Types::ValueKind::Float32,
                            .reporting = Input::Types::ReportingMode::Relative,
                            .components =
                                {
                                    {
                                        .index = 0,
                                        .name = "Value",
                                        .numeric =
                                            {
                                                .nativeStorage = Input::Types::NumericStorage::Float32,
                                                .normalization = Input::Types::NormalizationMode::Unipolar,
                                                .minimum = Input::Types::Scalar{0.0F},
                                                .maximum = Input::Types::Scalar{10.0F},
                                                .unit = Input::Types::Unit::Count,
                                            },
                                    }},
                        },
                        {
                            .name = "Vector Stick",
                            .persistentKey = "vector-stick",
                            .identity = {.standard = Input::Standard::Gamepad::RightStick},
                            .kind = Input::Types::ValueKind::Vector2F32,
                            .components =
                                {
                                    {
                                        .index = 0,
                                        .name = "X",
                                        .numeric =
                                            {
                                                .nativeStorage = Input::Types::NumericStorage::Float32,
                                                .normalization = Input::Types::NormalizationMode::Bipolar,
                                                .minimum = Input::Types::Scalar{-10.0F},
                                                .maximum = Input::Types::Scalar{10.0F},
                                                .neutral = Input::Types::Scalar{0.0F},
                                            },
                                    },
                                    {
                                        .index = 1,
                                        .name = "Y",
                                        .numeric =
                                            {
                                                .nativeStorage = Input::Types::NumericStorage::Float32,
                                                .normalization = Input::Types::NormalizationMode::Bipolar,
                                                .minimum = Input::Types::Scalar{-10.0F},
                                                .maximum = Input::Types::Scalar{10.0F},
                                                .neutral = Input::Types::Scalar{0.0F},
                                            },
                                    },
                                },
                        },
                    },
        };
        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("normalization device adds", deviceResult.ok()))
        {
            return;
        }

        const auto devicesResult = input.devices();
        if(!context.expectTrue("normalization descriptors resolve", devicesResult.ok()))
        {
            return;
        }
        const auto findElement = [&](std::string_view key)
        {
            return Input::Query::findElementByPersistentKey(devicesResult.value(), key, deviceResult.value());
        };
        const Input::Types::ElementInfo *unipolar = findElement("unipolar");
        const Input::Types::ElementInfo *bipolar = findElement("bipolar");
        const Input::Types::ElementInfo *vectorStick = findElement("vector-stick");
        const Input::Types::ElementInfo *physical = findElement("physical-sensor");
        const Input::Types::ElementInfo *relative = findElement("relative-count");
        if(!context.expectTrue(
               "normalization controls resolve",
               unipolar != nullptr && bipolar != nullptr && vectorStick != nullptr && physical != nullptr && relative != nullptr))
        {
            return;
        }

        Input::Types::Frame frame;
        static_cast<void>(context.expectTrue("initial unipolar value publishes", source.setAbsoluteValue(unipolar->id, 127.5F).ok()));
        static_cast<void>(context.expectTrue("initial bipolar value publishes", source.setAbsoluteValue(bipolar->id, std::int64_t{225}).ok()));
        static_cast<void>(context.expectTrue(
            "initial vector value publishes",
            source.setAbsoluteValue(vectorStick->id, Input::Types::Vector2F32{0.0F, 0.0F}).ok()));
        static_cast<void>(context.expectTrue("initial physical value publishes", source.setAbsoluteValue(physical->id, 5.0F).ok()));
        static_cast<void>(context.expectTrue("initial relative value publishes", source.addRelativeDelta(relative->id, 1.0F).ok()));
        static_cast<void>(context.expectTrue("normalization baseline captures", input.capture(frame).ok()));

        static_cast<void>(context.expectTrue("updated unipolar value publishes", source.setAbsoluteValue(unipolar->id, 255.0F).ok()));
        static_cast<void>(context.expectTrue("updated bipolar value publishes", source.setAbsoluteValue(bipolar->id, std::int64_t{250}).ok()));
        static_cast<void>(context.expectTrue(
            "updated vector value publishes",
            source.setAbsoluteValue(vectorStick->id, Input::Types::Vector2F32{-5.0F, 7.5F}).ok()));
        static_cast<void>(context.expectTrue("updated physical value publishes", source.setAbsoluteValue(physical->id, 6.0F).ok()));
        static_cast<void>(context.expectTrue("relative source delta publishes", source.addRelativeDelta(relative->id, 5.0F).ok()));
        if(!context.expectTrue("normalization update captures", input.capture(frame).ok()))
        {
            return;
        }

        const Input::Types::ControlState *unipolarState =
            frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Gamepad::LeftTrigger});
        const double *unipolarValue = unipolarState == nullptr ? nullptr : std::get_if<double>(&unipolarState->value);
        static_cast<void>(context.expectTrue(
            "unipolar logical value maps the declared range",
            unipolarState != nullptr && unipolarState->kind == Input::Types::ValueKind::Float64 && unipolarValue != nullptr &&
                std::fabs(*unipolarValue - 1.0) < 0.000001));

        const Input::Types::ControlState *bipolarState =
            frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Gamepad::RightTrigger});
        const double *bipolarValue = bipolarState == nullptr ? nullptr : std::get_if<double>(&bipolarState->value);
        static_cast<void>(context.expectTrue(
            "bipolar logical value maps around its declared neutral",
            bipolarValue != nullptr && std::fabs(*bipolarValue - 0.8) < 0.000001));

        const Input::Types::ControlState *vectorState =
            frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Gamepad::RightStick});
        const auto *vectorValue = vectorState == nullptr ? nullptr : std::get_if<Input::Types::Vector2F64>(&vectorState->value);
        static_cast<void>(context.expectTrue(
            "vector logical value normalizes each component",
            vectorValue != nullptr && std::fabs(vectorValue->x + 0.5) < 0.000001 && std::fabs(vectorValue->y - 0.75) < 0.000001));

        const Input::Types::ElementEvent *rawUnipolarEvent = nullptr;
        for(const Input::Types::Event &event : frame.sourceEvents())
        {
            const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data);
            if(elementEvent != nullptr && elementEvent->id == unipolar->id)
            {
                rawUnipolarEvent = elementEvent;
            }
        }
        const float *rawUnipolar = rawUnipolarEvent == nullptr ? nullptr : std::get_if<float>(&rawUnipolarEvent->value);
        static_cast<void>(context.expectTrue("source details preserve the exact raw value", rawUnipolar != nullptr && *rawUnipolar == 255.0F));

        const Input::Types::ElementInfo *publicDescriptor = findElement("unipolar");
        const float *sourceMinimum =
            publicDescriptor == nullptr || publicDescriptor->components.empty() || !publicDescriptor->components.front().numeric.minimum.has_value()
                ? nullptr
                : std::get_if<float>(&*publicDescriptor->components.front().numeric.minimum);
        static_cast<void>(context.expectTrue("descriptor retains the backend range", sourceMinimum != nullptr && *sourceMinimum == 0.0F));

        const Input::Types::Event *logicalValueEvent = nullptr;
        for(const Input::Types::Event &event : frame.events())
        {
            const auto *valueEvent = std::get_if<Input::Types::ControlValueEvent>(&event.data);
            if(valueEvent != nullptr && valueEvent->identity.standard == Input::Standard::Gamepad::LeftTrigger)
            {
                logicalValueEvent = &event;
                break;
            }
        }
        const auto *leftTriggerEvent =
            logicalValueEvent == nullptr ? nullptr : std::get_if<Input::Types::ControlValueEvent>(&logicalValueEvent->data);
        const double *eventValue = leftTriggerEvent == nullptr ? nullptr : std::get_if<double>(&leftTriggerEvent->value);
        static_cast<void>(context.expectTrue(
            "logical value event carries normalized value and prior logical value",
            leftTriggerEvent != nullptr && leftTriggerEvent->previousKnown && eventValue != nullptr && std::fabs(*eventValue - 1.0) < 0.000001 &&
                std::get_if<double>(&leftTriggerEvent->previousValue) != nullptr &&
                std::fabs(*std::get_if<double>(&leftTriggerEvent->previousValue) - 0.5) < 0.000001));

        const Input::Types::ElementState *rawPhysical = frame.state(physical->id);
        const float *physicalValue = rawPhysical == nullptr ? nullptr : std::get_if<float>(&rawPhysical->value);
        static_cast<void>(context.expectTrue("physical sensor values keep their units", physicalValue != nullptr && *physicalValue == 6.0F));

        const Input::Types::ElementEvent *rawRelativeEvent = nullptr;
        for(const Input::Types::Event &event : frame.sourceEvents())
        {
            const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data);
            if(elementEvent != nullptr && elementEvent->id == relative->id)
            {
                rawRelativeEvent = elementEvent;
            }
        }
        const float *relativeValue = rawRelativeEvent == nullptr ? nullptr : std::get_if<float>(&rawRelativeEvent->value);
        static_cast<void>(context.expectTrue("relative values retain their reported deltas", relativeValue != nullptr && *relativeValue == 5.0F));

        const Input::Types::ControlState *aggregate =
            frame.findControlState(deviceResult.value(), {.standard = Input::Standard::Gamepad::LeftTrigger});
        static_cast<void>(context.expectTrue(
            "aggregate state is the logical value",
            aggregate != nullptr && std::get_if<double>(&aggregate->value) != nullptr &&
                std::fabs(*std::get_if<double>(&aggregate->value) - 1.0) < 0.000001));

        static_cast<void>(context.expectTrue("normalization source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("normalization system closes", input.close().ok()));
    }

} // namespace

namespace GameWIP::Test
{
    int runInputTests(const InputTestOptions &options)
    {
        const TestSupport::Types::Reporting::Options reportOptions = Internal::RunnerHelpers::makeReportingOptions(options);

        TestSupport::Runner runner(reportOptions);
        runner.runSuite("Input control names", testStandardControlNames);
        runner.runSuite("Input value components", testValueComponents);
        runner.runSuite("Input system lifecycle", testSystemLifecycle);
        runner.runSuite("Synthetic input source", testSyntheticSource);
        runner.runSuite("Input decoder source grouping", InputGroupTests::testSourceGrouping);
        runner.runSuite("Input decoder descriptor view stability", InputGroupTests::testDescriptorViewStability);
        runner.runSuite("Input decoder Feature requests", InputFeatureTests::testFeatureRequests);
        runner.runSuite("Input decoder failures", InputFailureTests::testDecoderFailures);
        runner.runSuite("Input invalid report details", InputFailureTests::testInvalidReportDetails);
        runner.runSuite("Input decoder device metadata", InputMetadataTests::testDeviceMetadata);
        runner.runSuite("Input decoder control visibility", InputVisibilityTests::testControlVisibility);
        runner.runSuite("Input frame change summaries", testFrameChangeSummaries);
        runner.runSuite("Input compact frame queries", testCompactFrameQueries);
        runner.runSuite("Input event-only frame queries", testEventOnlyFrameQueries);
        runner.runSuite("Input generic control identity scope", testGenericControlsStayDeviceLocal);
        runner.runSuite("Input semantic identity across devices", testStandardQueriesAcrossDevices);
        runner.runSuite("Input logical numeric event sequence", testLogicalNumericEventSequence);
        runner.runSuite("Input logical frame normalization", testLogicalFrameNormalization);
        runner.runSuite("Discontinuous frame change summaries", testDiscontinuousFrameChangeSummaries);
        InputPlatform::registerSuites(runner);

        return Internal::RunnerHelpers::finalizeRunner(runner);
    }
} // namespace GameWIP::Test
