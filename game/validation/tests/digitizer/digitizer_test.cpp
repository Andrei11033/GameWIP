/// @file digitizer_test.cpp
/// @brief Tests usage-based HID Digitizer contact decoding.

#include "validation/tests/digitizer/digitizer_test.h"

#include "input/extensions/digitizer/decoder.h"
#include "input/input.h"
#include "input/synthetic.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace GameWIP::Test::DigitizerTests
{
    namespace Input = GameWIP::Input;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    namespace
    {
        [[nodiscard]] Input::Types::ComponentInfo rangedComponent(
            std::string_view name,
            Input::Types::NumericStorage storage,
            std::uint64_t minimum,
            std::uint64_t maximum)
        {
            return {
                .index = 0,
                .name = std::string{name},
                .numeric =
                    {
                        .nativeStorage = storage,
                        .normalization = Input::Types::NormalizationMode::Unipolar,
                        .minimum = Input::Types::Scalar{minimum},
                        .maximum = Input::Types::Scalar{maximum},
                    },
            };
        }

        [[nodiscard]] Input::Types::SyntheticElementDescription hidElement(
            std::string_view name,
            std::string_view key,
            Input::Types::ValueKind kind,
            std::uint32_t usagePage,
            std::uint32_t usage,
            std::uint32_t collection,
            std::vector<Input::Types::ComponentInfo> components = {},
            std::uint32_t component = 0)
        {
            return {
                .name = std::string{name},
                .persistentKey = std::string{key},
                .identity =
                    {
                        .hid =
                            Input::Types::HidControlId{
                                .usagePage = usagePage,
                                .usage = usage,
                                .collection = collection,
                                .reportId = 1,
                                .component = component,
                            },
                    },
                .kind = kind,
                .reporting = Input::Types::ReportingMode::Absolute,
                .components = std::move(components),
            };
        }

        [[nodiscard]] const Input::Types::ElementInfo *findElement(const Input::Types::DeviceInfo &device, std::string_view name) noexcept
        {
            const auto found = std::find_if(
                device.elements.begin(),
                device.elements.end(),
                [name](const Input::Types::ElementInfo &element)
                {
                    return element.name == name;
                });
            return found == device.elements.end() ? nullptr : &*found;
        }

        [[nodiscard]] const Input::Types::ElementEvent *findElementEvent(const Input::Types::Frame &frame, Input::Types::ElementId id) noexcept
        {
            for(const Input::Types::Event &event : frame.events())
            {
                const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data);
                if(elementEvent != nullptr && elementEvent->id == id)
                {
                    return elementEvent;
                }
            }
            return nullptr;
        }

        [[nodiscard]] Input::Types::Configuration configurationWithoutNativeBackends()
        {
            Input::Types::Configuration configuration{};
            configuration.enabledBackends.emplace();
            configuration.captureSourceDetails = true;
            return configuration;
        }
    } // namespace

    void testContactDecoding(TestSupport::Context &context)
    {
        // Register by generic HID usages; this synthetic source deliberately has no vendor/product identity.
        Input::System input;
        if(!context.expectTrue("Digitizer decoder registers", Input::Extensions::Digitizer::addTo(input).ok()))
        {
            return;
        }
        if(!context.expectTrue("Digitizer test system opens", input.open(configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("Digitizer synthetic source attaches", source.attach(input).ok()))
        {
            return;
        }

        Input::Types::SyntheticDeviceDescription description{
            .name = "Generic HID Digitizer Test",
            .persistentKey = "test:generic-digitizer",
        };
        description.elements.push_back(hidElement("Tip switch", "tip-switch", Input::Types::ValueKind::Boolean, 0x0D, 0x42, 4));
        description.elements.push_back(hidElement("In range", "in-range", Input::Types::ValueKind::Boolean, 0x0D, 0x32, 4));
        description.elements.push_back(hidElement("Confidence", "confidence", Input::Types::ValueKind::Boolean, 0x0D, 0x47, 4));
        description.elements.push_back(hidElement("Contact ID", "contact-id", Input::Types::ValueKind::UnsignedInteger, 0x0D, 0x51, 4));
        description.elements.push_back(hidElement("Scan Time", "scan-time", Input::Types::ValueKind::UnsignedInteger, 0x0D, 0x56, 0));
        description.elements.push_back(hidElement(
            "X",
            "x",
            Input::Types::ValueKind::UnsignedInteger,
            0x01,
            0x30,
            4,
            {rangedComponent("X", Input::Types::NumericStorage::Unsigned16, 0, 1023)}));
        description.elements.push_back(hidElement(
            "Y",
            "y",
            Input::Types::ValueKind::UnsignedInteger,
            0x01,
            0x31,
            4,
            {rangedComponent("Y", Input::Types::NumericStorage::Unsigned16, 0, 1023)}));
        description.elements.push_back(hidElement(
            "Pressure",
            "pressure",
            Input::Types::ValueKind::UnsignedInteger,
            0x0D,
            0x30,
            4,
            {rangedComponent("Pressure", Input::Types::NumericStorage::Unsigned8, 0, 255)}));
        description.elements.push_back(hidElement("Unrelated X", "unrelated-x", Input::Types::ValueKind::UnsignedInteger, 0x01, 0x30, 9));
        description.elements.push_back(hidElement("Unrelated Y", "unrelated-y", Input::Types::ValueKind::UnsignedInteger, 0x01, 0x31, 9));

        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("generic HID Digitizer device adds", deviceResult.ok()))
        {
            return;
        }

        auto devicesResult = input.devices();
        if(!context.expectTrue("Digitizer device descriptors query", devicesResult.ok()))
        {
            return;
        }
        const auto device = std::find_if(
            devicesResult.value().begin(),
            devicesResult.value().end(),
            [&deviceResult](const Input::Types::DeviceInfo &candidate)
            {
                return candidate.id == deviceResult.value();
            });
        if(!context.expectTrue("generic HID Digitizer logical device resolves", device != devicesResult.value().end()))
        {
            return;
        }

        const Input::Types::ElementInfo *active = findElement(*device, "Contact 1 Active");
        const Input::Types::ElementInfo *position = findElement(*device, "Contact 1 Position");
        const Input::Types::ElementInfo *pressure = findElement(*device, "Contact 1 Pressure");
        if(!context.expectTrue("generic contact controls are published", active != nullptr && position != nullptr && pressure != nullptr))
        {
            return;
        }
        const Input::Types::ControlIdentity activeIdentity = active->identity;
        const Input::Types::ElementId positionId = position->id;
        const Input::Types::ControlIdentity pressureIdentity = pressure->identity;
        static_cast<void>(context.expectTrue(
            "Digitizer usages in one collection do not decode unrelated coordinates",
            findElement(*device, "Contact 2 Position") == nullptr));

        const Input::Types::ElementInfo *tipSwitch = findElement(*device, "Tip switch");
        const Input::Types::ElementInfo *inRange = findElement(*device, "In range");
        const Input::Types::ElementInfo *confidence = findElement(*device, "Confidence");
        const Input::Types::ElementInfo *contactId = findElement(*device, "Contact ID");
        const Input::Types::ElementInfo *x = findElement(*device, "X");
        const Input::Types::ElementInfo *y = findElement(*device, "Y");
        const Input::Types::ElementInfo *rawPressure = findElement(*device, "Pressure");
        if(!context.expectTrue(
               "decoded native HID controls are suppressed",
               tipSwitch == nullptr && inRange == nullptr && confidence == nullptr && contactId == nullptr && x == nullptr && y == nullptr &&
                   rawPressure == nullptr && findElement(*device, "Scan Time") == nullptr))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "unmapped HID controls remain available",
            findElement(*device, "Unrelated X") != nullptr && findElement(*device, "Unrelated Y") != nullptr));

        const auto tipSwitchId = source.findElement(deviceResult.value(), "tip-switch");
        const auto inRangeId = source.findElement(deviceResult.value(), "in-range");
        const auto confidenceId = source.findElement(deviceResult.value(), "confidence");
        const auto contactIdValue = source.findElement(deviceResult.value(), "contact-id");
        const auto scanTimeId = source.findElement(deviceResult.value(), "scan-time");
        const auto xId = source.findElement(deviceResult.value(), "x");
        const auto yId = source.findElement(deviceResult.value(), "y");
        const auto pressureId = source.findElement(deviceResult.value(), "pressure");
        if(!context.expectTrue(
               "synthetic source resolves its hidden native elements for report injection",
               tipSwitchId.ok() && inRangeId.ok() && confidenceId.ok() && contactIdValue.ok() && scanTimeId.ok() && xId.ok() && yId.ok() &&
                   pressureId.ok()))
        {
            return;
        }

        // One frame carries contact values while a source-level Scan Time report remains internal metadata.
        static_cast<void>(context.expectTrue("tip switch reports", source.setAbsoluteValue(tipSwitchId.value(), true).ok()));
        static_cast<void>(context.expectTrue("in-range reports", source.setAbsoluteValue(inRangeId.value(), true).ok()));
        static_cast<void>(context.expectTrue("confidence reports", source.setAbsoluteValue(confidenceId.value(), true).ok()));
        static_cast<void>(context.expectTrue("contact ID reports", source.setAbsoluteValue(contactIdValue.value(), std::uint64_t{7}).ok()));
        static_cast<void>(context.expectTrue("scan time reports", source.setAbsoluteValue(scanTimeId.value(), std::uint64_t{31'106}).ok()));
        static_cast<void>(context.expectTrue("X coordinate reports", source.setAbsoluteValue(xId.value(), std::uint64_t{256}).ok()));
        static_cast<void>(context.expectTrue("Y coordinate reports", source.setAbsoluteValue(yId.value(), std::uint64_t{768}).ok()));
        static_cast<void>(context.expectTrue("pressure reports", source.setAbsoluteValue(pressureId.value(), std::uint64_t{128}).ok()));

        Input::Types::Frame frame;
        if(!context.expectTrue("Digitizer contact frame captures", input.capture(frame).ok()))
        {
            return;
        }

        const auto activeControl = frame.findControlState(deviceResult.value(), activeIdentity);
        static_cast<void>(context.expectTrue("contact Active follows the HID tip switch", activeControl != nullptr && activeControl->active));

        const Input::Types::ElementEvent *positionEvent = findElementEvent(frame, positionId);
        const auto *positionValue = positionEvent == nullptr ? nullptr : std::get_if<Input::Types::Vector2F64>(&positionEvent->value);
        static_cast<void>(context.expectTrue(
            "logical contact position normalizes declared absolute ranges",
            positionValue != nullptr && std::fabs(positionValue->x - (256.0 / 1023.0)) < 0.000001 &&
                std::fabs(positionValue->y - (768.0 / 1023.0)) < 0.000001));

        const auto pressureControl = frame.findControlState(deviceResult.value(), pressureIdentity);
        const auto *pressureValue = pressureControl == nullptr ? nullptr : std::get_if<double>(&pressureControl->value);
        static_cast<void>(context.expectTrue(
            "logical pressure normalizes its declared absolute range",
            pressureValue != nullptr && std::fabs(*pressureValue - (128.0 / 255.0)) < 0.000001));

        const Input::Types::ElementEvent *rawPositionEvent = nullptr;
        for(const Input::Types::Event &event : frame.sourceEvents())
        {
            const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data);
            if(elementEvent != nullptr && elementEvent->id == xId.value())
            {
                rawPositionEvent = elementEvent;
                break;
            }
        }
        const auto *rawXValue = rawPositionEvent == nullptr ? nullptr : std::get_if<std::uint64_t>(&rawPositionEvent->value);
        static_cast<void>(context.expectTrue("suppressed native fields are omitted from source events", rawXValue == nullptr));

        // Losing either coordinate invalidates the combined contact position until both recover.
        static_cast<void>(context.expectTrue("X coordinate invalidates", source.invalidate(xId.value()).ok()));
        if(!context.expectTrue("invalidated Digitizer frame captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "derived position becomes unavailable when a required field is unknown",
            frame.state(positionId) != nullptr && frame.state(positionId)->validity == Input::Types::ValueValidity::Unavailable));

        static_cast<void>(context.expectTrue("X coordinate recovers", source.setAbsoluteValue(xId.value(), std::uint64_t{512}).ok()));
        if(!context.expectTrue("recovered Digitizer frame captures", input.capture(frame).ok()))
        {
            return;
        }
        positionEvent = findElementEvent(frame, positionId);
        positionValue = positionEvent == nullptr ? nullptr : std::get_if<Input::Types::Vector2F64>(&positionEvent->value);
        static_cast<void>(context.expectTrue("derived position recovers after both fields are known", positionValue != nullptr));

        // Distinct HID components in one Digitizer collection represent separate contact slots.
        Input::Synthetic::Source multipleContactSource;
        if(!context.expectTrue("multi-contact synthetic source attaches", multipleContactSource.attach(input).ok()))
        {
            return;
        }

        Input::Types::SyntheticDeviceDescription multipleContactDescription{
            .name = "Generic HID Multi-Contact Test",
            .persistentKey = "test:generic-multi-contact-digitizer",
        };
        multipleContactDescription.elements.push_back(
            hidElement("Contact 1 Tip Switch", "contact-1-tip", Input::Types::ValueKind::Boolean, 0x0D, 0x42, 4, {}, 0));
        multipleContactDescription.elements.push_back(
            hidElement("Contact 1 Identifier", "contact-1-id", Input::Types::ValueKind::UnsignedInteger, 0x0D, 0x51, 4, {}, 0));
        multipleContactDescription.elements.push_back(hidElement(
            "Contact 1 X",
            "contact-1-x",
            Input::Types::ValueKind::UnsignedInteger,
            0x01,
            0x30,
            4,
            {rangedComponent("X", Input::Types::NumericStorage::Unsigned16, 0, 1023)},
            0));
        multipleContactDescription.elements.push_back(hidElement(
            "Contact 1 Y",
            "contact-1-y",
            Input::Types::ValueKind::UnsignedInteger,
            0x01,
            0x31,
            4,
            {rangedComponent("Y", Input::Types::NumericStorage::Unsigned16, 0, 1023)},
            0));
        multipleContactDescription.elements.push_back(
            hidElement("Contact 2 Tip Switch", "contact-2-tip", Input::Types::ValueKind::Boolean, 0x0D, 0x42, 4, {}, 1));
        multipleContactDescription.elements.push_back(
            hidElement("Contact 2 Identifier", "contact-2-id", Input::Types::ValueKind::UnsignedInteger, 0x0D, 0x51, 4, {}, 1));
        multipleContactDescription.elements.push_back(hidElement(
            "Contact 2 X",
            "contact-2-x",
            Input::Types::ValueKind::UnsignedInteger,
            0x01,
            0x30,
            4,
            {rangedComponent("X", Input::Types::NumericStorage::Unsigned16, 0, 1023)},
            1));
        multipleContactDescription.elements.push_back(hidElement(
            "Contact 2 Y",
            "contact-2-y",
            Input::Types::ValueKind::UnsignedInteger,
            0x01,
            0x31,
            4,
            {rangedComponent("Y", Input::Types::NumericStorage::Unsigned16, 0, 1023)},
            1));

        const auto multipleContactDeviceResult = multipleContactSource.addDevice(multipleContactDescription);
        if(!context.expectTrue("multi-contact HID device adds", multipleContactDeviceResult.ok()))
        {
            return;
        }
        const Input::Types::DeviceId multipleContactDeviceId = multipleContactDeviceResult.value();

        auto multipleContactDevicesResult = input.devices();
        if(!context.expectTrue("multi-contact device descriptors query", multipleContactDevicesResult.ok()))
        {
            return;
        }
        const auto multipleContactDevice = std::find_if(
            multipleContactDevicesResult.value().begin(),
            multipleContactDevicesResult.value().end(),
            [multipleContactDeviceId](const Input::Types::DeviceInfo &candidate)
            {
                return candidate.id == multipleContactDeviceId;
            });
        if(!context.expectTrue(
               "multi-contact logical device resolves",
               multipleContactDevice != multipleContactDevicesResult.value().end()))
        {
            return;
        }

        const Input::Types::ElementInfo *contact1Active = findElement(*multipleContactDevice, "Contact 1 Active");
        const Input::Types::ElementInfo *contact1Position = findElement(*multipleContactDevice, "Contact 1 Position");
        const Input::Types::ElementInfo *contact2Active = findElement(*multipleContactDevice, "Contact 2 Active");
        const Input::Types::ElementInfo *contact2Position = findElement(*multipleContactDevice, "Contact 2 Position");
        if(!context.expectTrue(
               "distinct HID components publish two independent contacts",
               contact1Active != nullptr && contact1Position != nullptr && contact2Active != nullptr && contact2Position != nullptr))
        {
            return;
        }
        const Input::Types::ControlIdentity contact1ActiveIdentity = contact1Active->identity;
        const Input::Types::ElementId contact1PositionId = contact1Position->id;
        const Input::Types::ControlIdentity contact2ActiveIdentity = contact2Active->identity;
        const Input::Types::ElementId contact2PositionId = contact2Position->id;

        const auto contact1TipId = multipleContactSource.findElement(multipleContactDeviceId, "contact-1-tip");
        const auto contact1Id = multipleContactSource.findElement(multipleContactDeviceId, "contact-1-id");
        const auto contact1XId = multipleContactSource.findElement(multipleContactDeviceId, "contact-1-x");
        const auto contact1YId = multipleContactSource.findElement(multipleContactDeviceId, "contact-1-y");
        const auto contact2TipId = multipleContactSource.findElement(multipleContactDeviceId, "contact-2-tip");
        const auto contact2Id = multipleContactSource.findElement(multipleContactDeviceId, "contact-2-id");
        const auto contact2XId = multipleContactSource.findElement(multipleContactDeviceId, "contact-2-x");
        const auto contact2YId = multipleContactSource.findElement(multipleContactDeviceId, "contact-2-y");
        if(!context.expectTrue(
               "synthetic source resolves both contacts' native fields",
               contact1TipId.ok() && contact1Id.ok() && contact1XId.ok() && contact1YId.ok() && contact2TipId.ok() &&
                   contact2Id.ok() && contact2XId.ok() && contact2YId.ok()))
        {
            return;
        }

        const auto reportContactValue =
            [&context, &multipleContactSource](
                std::string_view message,
                Input::Types::ElementId element,
                Input::Types::Value value)
        {
            static_cast<void>(context.expectTrue(message, multipleContactSource.setAbsoluteValue(element, value).ok()));
        };
        reportContactValue("first contact becomes active", contact1TipId.value(), true);
        reportContactValue("first contact identifier reports", contact1Id.value(), std::uint64_t{7});
        reportContactValue("first contact X reports", contact1XId.value(), std::uint64_t{256});
        reportContactValue("first contact Y reports", contact1YId.value(), std::uint64_t{768});
        reportContactValue("second contact becomes active", contact2TipId.value(), true);
        reportContactValue("second contact identifier reports", contact2Id.value(), std::uint64_t{8});
        reportContactValue("second contact X reports", contact2XId.value(), std::uint64_t{512});
        reportContactValue("second contact Y reports", contact2YId.value(), std::uint64_t{256});
        if(!context.expectTrue("two-contact Digitizer frame captures", input.capture(frame).ok()))
        {
            return;
        }

        const auto contact1State = frame.findControlState(multipleContactDeviceId, contact1ActiveIdentity);
        const auto contact2State = frame.findControlState(multipleContactDeviceId, contact2ActiveIdentity);
        static_cast<void>(context.expectTrue(
            "both decoded contacts are active",
            contact1State != nullptr && contact1State->active && contact2State != nullptr && contact2State->active));

        const Input::Types::ElementEvent *contact1PositionEvent = findElementEvent(frame, contact1PositionId);
        const Input::Types::ElementEvent *contact2PositionEvent = findElementEvent(frame, contact2PositionId);
        const auto *contact1PositionValue =
            contact1PositionEvent == nullptr ? nullptr : std::get_if<Input::Types::Vector2F64>(&contact1PositionEvent->value);
        const auto *contact2PositionValue =
            contact2PositionEvent == nullptr ? nullptr : std::get_if<Input::Types::Vector2F64>(&contact2PositionEvent->value);
        static_cast<void>(context.expectTrue(
            "both decoded contacts retain their own normalized positions",
            contact1PositionValue != nullptr && contact2PositionValue != nullptr &&
                std::fabs(contact1PositionValue->x - (256.0 / 1023.0)) < 0.000001 &&
                std::fabs(contact1PositionValue->y - (768.0 / 1023.0)) < 0.000001 &&
                std::fabs(contact2PositionValue->x - (512.0 / 1023.0)) < 0.000001 &&
                std::fabs(contact2PositionValue->y - (256.0 / 1023.0)) < 0.000001));

        static_cast<void>(context.expectTrue("multi-contact source detaches", multipleContactSource.detach().ok()));
        static_cast<void>(context.expectTrue("Digitizer source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("Digitizer system closes", input.close().ok()));
    }
} // namespace GameWIP::Test::DigitizerTests

namespace GameWIP::Test
{
    int runDigitizerTests(const DigitizerTestOptions &options)
    {
        const TestSupport::Types::Reporting::Options reportOptions = Internal::RunnerHelpers::makeReportingOptions(options);
        TestSupport::Runner runner(reportOptions);
        runner.runSuite("Usage-based HID Digitizer contact decoding", DigitizerTests::testContactDecoding);
        return Internal::RunnerHelpers::finalizeRunner(runner);
    }
} // namespace GameWIP::Test
