/// @file action_selectors_test.inl
/// @brief Verifies device and element selection for Action bindings.
void testSelectors(TestSupport::Context &context)
{
    InputFixture fixture;
    if(!context.expectTrue("synthetic Input fixture starts", fixture.start()))
    {
        return;
    }

    const Input::Types::DeviceInfo *device = fixture.primaryDescriptor();
    const Input::Types::ElementInfo *key = Input::Query::findElementByPersistentKey(fixture.devices(), "key-a", fixture.primaryDevice);
    const Input::Types::ElementInfo *axis = Input::Query::findElementByPersistentKey(fixture.devices(), "axis", fixture.primaryDevice);
    const Input::Types::ElementInfo *sensor = Input::Query::findElementByPersistentKey(fixture.devices(), "vector-value", fixture.primaryDevice);
    if(!context.expectTrue("synthetic descriptors resolve", device != nullptr && key != nullptr && axis != nullptr && sensor != nullptr))
    {
        return;
    }

    static_cast<void>(context.expectEq("device persistent key is retained", std::string_view{"action-test-device"}, device->persistentKey));
    static_cast<void>(context.expectEq("device origin is Virtual", Input::Types::DeviceOrigin::Virtual, device->origin));
    static_cast<void>(context.expectEq("key category infers Button", Input::Types::ControlKind::Button, key->controlKind));
    static_cast<void>(context.expectEq("axis category infers Axis", Input::Types::ControlKind::Axis, axis->controlKind));
    static_cast<void>(context.expectEq("sensor category stays unclassified", Input::Types::ControlKind::Unknown, sensor->controlKind));

    const Action::Types::Binding::Chord standardChord{.controls = {Action::Standard::Key::Escape}};
    static_cast<void>(context.expectTrue(
        "standard controls can be bound directly",
        standardChord.controls.size() == 1 && standardChord.controls.front().element.standard == Action::Standard::Key::Escape));

    const Input::Types::DeviceSelector anyDevice{};
    static_cast<void>(context.expectTrue("empty device selector matches any device", Input::Query::matches(*device, anyDevice)));

    const Input::Types::DeviceSelector exactDevice{
        .persistentKey = device->persistentKey,
        .origin = Input::Types::DeviceOrigin::Virtual,
    };
    static_cast<void>(context.expectTrue("device selector combines criteria", Input::Query::matches(*device, exactDevice)));

    const Input::Types::DeviceSelector mismatchedDevice{.origin = Input::Types::DeviceOrigin::Physical};
    static_cast<void>(context.expectFalse("device selector rejects mismatched origin", Input::Query::matches(*device, mismatchedDevice)));

    const Input::Types::DeviceSelector invalidOrigin{.origin = static_cast<Input::Types::DeviceOrigin>(255)};
    static_cast<void>(context.expectFalse("device selector rejects an invalid origin", Input::Query::matches(*device, invalidOrigin)));

    const Input::Types::ElementSelector buttonSelector{
        .persistentKey = "key-a",
        .kind = Input::Types::ValueKind::Boolean,
        .reporting = Input::Types::ReportingMode::Absolute,
        .controlKind = Input::Types::ControlKind::Button,
    };
    static_cast<void>(context.expectTrue("element selector matches every supplied criterion", Input::Query::matches(*key, buttonSelector)));

    const Input::Types::ElementSelector wrongClass{.controlKind = Input::Types::ControlKind::Axis};
    static_cast<void>(context.expectFalse("control class filters without changing value kind", Input::Query::matches(*key, wrongClass)));

    const Input::Types::ElementSelector invalidClass{.controlKind = static_cast<Input::Types::ControlKind>(255)};
    static_cast<void>(context.expectFalse("invalid control class is rejected", Input::Query::matches(*key, invalidClass)));
}
