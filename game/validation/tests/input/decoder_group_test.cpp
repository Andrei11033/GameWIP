/// @file decoder_group_test.cpp
/// @brief Tests logical device grouping through the public Input decoder API.

#include "validation/tests/input/decoder_group_test.h"
#include "validation/tests/input/input_configuration.h"

#include "input/decoder.h"
#include "input/synthetic.h"
#include "input/standard.h"
#include "input/system.h"
#include "test_support/test_support.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace GameWIP::Test::InputGroupTests
{
    namespace Input = GameWIP::Input;
    namespace InputTest = GameWIP::Test::InputTests;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    namespace
    {
        class SourceGroupProbe final : public Input::Decoder
        {
        public:
            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &writer) noexcept override
            {
                for(const Input::SourceChangeView &change : batch.sources)
                {
                    if(change.change == Input::DescriptorChange::Removed)
                    {
                        if(const auto result = writer.removeElement(change.source, "decoded-button"); !result.ok())
                        {
                            return result;
                        }
                        continue;
                    }
                    if(change.change != Input::DescriptorChange::Added || sourceCount_ == sources_.size())
                    {
                        continue;
                    }

                    const std::span<const Input::BackendSourceRef> knownSources =
                        std::span<const Input::BackendSourceRef>{sources_}.first(sourceCount_);
                    const bool alreadyKnown = std::find(knownSources.begin(), knownSources.end(), change.source) != knownSources.end();
                    if(!alreadyKnown)
                    {
                        sources_[sourceCount_++] = change.source;

                        const Input::DecodedElementDescriptor descriptor{
                            .name = "Shared decoded button",
                            .persistentKey = "shared-button",
                            .kind = Input::Types::ValueKind::Boolean,
                        };
                        const auto result = writer.addElement(change.source, "decoded-button", descriptor);
                        if(!result.ok())
                        {
                            return result;
                        }
                        sharedElementsAdded_ = true;
                    }
                }

                if(sourceCount_ >= 2 && !submitted_)
                {
                    const auto result = writer.groupSources(
                        "test:physical-device",
                        std::span<const Input::BackendSourceRef>{sources_}.first(2),
                        Input::Types::IdentityConfidence::DeviceUnique);
                    groupStatus_ = result.status().code();
                    submitted_ = result.ok();
                }
                else if(sourceCount_ == sources_.size() && submitted_ && !regrouped_)
                {
                    const std::array reorderedSources{sources_[2], sources_[1]};
                    const auto result = writer.groupSources(
                        "test:physical-device",
                        std::span<const Input::BackendSourceRef>{reorderedSources},
                        Input::Types::IdentityConfidence::DeviceUnique);
                    regroupStatus_ = result.status().code();
                    regrouped_ = result.ok();
                }

                return Status::Result<void>::success();
            }

            [[nodiscard]] bool submitted() const noexcept
            {
                return submitted_;
            }

            [[nodiscard]] Status::Code groupStatus() const noexcept
            {
                return groupStatus_;
            }

            [[nodiscard]] bool regrouped() const noexcept
            {
                return regrouped_;
            }

            [[nodiscard]] Status::Code regroupStatus() const noexcept
            {
                return regroupStatus_;
            }

            [[nodiscard]] bool sharedElementsAdded() const noexcept
            {
                return sharedElementsAdded_;
            }

        private:
            std::array<Input::BackendSourceRef, 3> sources_{};
            std::size_t sourceCount_ = 0;
            Status::Code groupStatus_ = Status::Code::Unknown;
            Status::Code regroupStatus_ = Status::Code::Unknown;
            bool submitted_ = false;
            bool regrouped_ = false;
            bool sharedElementsAdded_ = false;
        };

        class DescriptorViewProbe final : public Input::Decoder
        {
        public:
            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &) noexcept override
            {
                for(const Input::SourceChangeView &change : batch.sources)
                {
                    const Input::SourceDescriptorView &descriptor = change.descriptor;
                    valid_ = valid_ && descriptor.backend == Input::Types::BackendKind::Synthetic && descriptor.backendName == "Synthetic" &&
                             descriptor.origin == Input::Types::DeviceOrigin::Virtual && descriptor.manufacturer == "GameWIP" &&
                             descriptor.persistentKey.starts_with("synthetic:descriptor-view:") &&
                             (descriptor.name == "Descriptor Device A" || descriptor.name == "Descriptor Device B" ||
                              descriptor.name == "Descriptor Device C" || descriptor.name == "Descriptor Device D");
                }

                for(const Input::ElementChangeView &change : batch.elements)
                {
                    const Input::ElementDescriptorView &descriptor = change.descriptor;
                    valid_ = valid_ && descriptor.name == "Descriptor Vector" && descriptor.persistentKey.starts_with("vector-") &&
                             descriptor.kind == Input::Types::ValueKind::Vector2F32 && descriptor.components.size() == 2 &&
                             descriptor.components[0].index == 0 && descriptor.components[0].name == "Horizontal component name" &&
                             descriptor.components[1].index == 1 && descriptor.components[1].name == "Vertical component name";
                }

                sawSourceRemoval_ = sawSourceRemoval_ || std::any_of(
                                                             batch.sources.begin(),
                                                             batch.sources.end(),
                                                             [](const Input::SourceChangeView &change)
                                                             {
                                                                 return change.change == Input::DescriptorChange::Removed;
                                                             });
                sawElementRemoval_ = sawElementRemoval_ || std::any_of(
                                                               batch.elements.begin(),
                                                               batch.elements.end(),
                                                               [](const Input::ElementChangeView &change)
                                                               {
                                                                   return change.change == Input::DescriptorChange::Removed;
                                                               });
                return Status::Result<void>::success();
            }

            [[nodiscard]] bool descriptorsRemainValid() const noexcept
            {
                return valid_;
            }

            [[nodiscard]] bool sawSourceRemoval() const noexcept
            {
                return sawSourceRemoval_;
            }

            [[nodiscard]] bool sawElementRemoval() const noexcept
            {
                return sawElementRemoval_;
            }

        private:
            bool valid_ = true;
            bool sawSourceRemoval_ = false;
            bool sawElementRemoval_ = false;
        };
    } // namespace

    void testSourceGrouping(TestSupport::Context &context)
    {
        // Register a decoder that groups the two synthetic backend sources.
        Input::System input;
        auto decoder = std::make_unique<SourceGroupProbe>();
        SourceGroupProbe *probe = decoder.get();
        const Input::Types::Configuration configuration = InputTest::configurationWithoutNativeBackends();
        if(!context.expectTrue("grouping decoder registers", input.addDecoder("source-group-probe", std::move(decoder)).ok()) ||
           !context.expectTrue("grouping system opens", input.open(configuration).ok()))
        {
            return;
        }

        Input::Synthetic::Source firstSource;
        Input::Synthetic::Source secondSource;
        Input::Synthetic::Source thirdSource;
        if(!context.expectTrue("first grouping source attaches", firstSource.attach(input).ok()) ||
           !context.expectTrue("second grouping source attaches", secondSource.attach(input).ok()))
        {
            return;
        }

        // Add separate backend descriptors for the same decoder-identified device.
        const Input::Types::SyntheticDeviceDescription firstDescription{
            .name = "First Source",
            .persistentKey = "test:source:first",
            .elements =
                {
                    {
                        .name = "First Button",
                        .persistentKey = "first-button",
                        .identity = {.standard = Input::Standard::Key::A},
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                    {
                        .name = "First F18",
                        .persistentKey = "first-f18",
                        .identity = {.hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x6D}},
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                    {
                        .name = "First Trigger",
                        .persistentKey = "first-trigger",
                        .identity = {.standard = Input::Standard::Gamepad::LeftTrigger},
                        .kind = Input::Types::ValueKind::Float32,
                    },
                },
        };
        const Input::Types::SyntheticDeviceDescription secondDescription{
            .name = "Second Source",
            .persistentKey = "test:source:second",
            .elements =
                {
                    {
                        .name = "Second Button",
                        .persistentKey = "second-button",
                        .identity = {.standard = Input::Standard::Key::A},
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                    {
                        .name = "Second F18",
                        .persistentKey = "second-f18",
                        .identity = {.hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x6D}},
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                    {
                        .name = "Second Trigger",
                        .persistentKey = "second-trigger",
                        .identity = {.standard = Input::Standard::Gamepad::LeftTrigger},
                        .kind = Input::Types::ValueKind::Float32,
                    },
                },
        };
        const auto firstDevice = firstSource.addDevice(firstDescription);
        const auto secondDevice = secondSource.addDevice(secondDescription);
        if(!context.expectEq("first source device registration status", Status::Code::Success, firstDevice.status().code()) ||
           !context.expectEq("second source device registration status", Status::Code::Success, secondDevice.status().code()))
        {
            return;
        }

        Input::Types::Frame frame;
        const auto initialCapture = input.capture(frame);
        if(!context.expectEq("grouped device frame captures", Status::Code::Success, initialCapture.status().code()))
        {
            return;
        }

        // Verify the canonical ID and both source descriptors after grouping.
        const auto devicesResult = input.devices();
        if(!context.expectTrue("grouped device descriptors query", devicesResult.ok()))
        {
            return;
        }

        const std::span<const Input::Types::DeviceInfo> devices = devicesResult.value();
        static_cast<void>(context.expectTrue("two backend sources become one logical device", devices.size() == 1));
        if(devices.size() == 1)
        {
            static_cast<void>(context.expectEq("the first device ID is preserved", firstDevice.value(), devices.front().id));
            static_cast<void>(context.expectEq("both backend sources remain visible", std::size_t{2}, devices.front().sources.size()));
            static_cast<void>(context.expectEq(
                "the decoder identity is retained",
                std::string_view{"18:source-group-probetest:physical-device"},
                std::string_view{devices.front().persistentKey}));
            const std::size_t sharedElementCount = static_cast<std::size_t>(std::count_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "Shared decoded button";
                }));
            static_cast<void>(context.expectEq("shared decoded control is published once", std::size_t{1}, sharedElementCount));

            const auto decodedElement = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "Shared decoded button";
                });
            if(context.expectTrue("decoded element descriptor is available", decodedElement != devices.front().elements.end()))
            {
                static_cast<void>(context.expectEq(
                    "decoder-created element has authored provenance",
                    Input::Types::ValueProvenance::DecoderAuthored,
                    decodedElement->provenance));
                static_cast<void>(context.expectTrue("decoder-created element has a decoder identity", decodedElement->decoder.isValid()));

                const auto decoderName = input.decoderName(decodedElement->decoder);
                if(context.expectTrue("decoder identity resolves to its registered name", decoderName.ok()))
                {
                    static_cast<void>(context.expectEq("decoder name remains stable", std::string_view{"source-group-probe"}, decoderName.value()));
                }
            }

            const auto nativeElement = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "First Button";
                });
            if(context.expectTrue("native element descriptor is available", nativeElement != devices.front().elements.end()))
            {
                static_cast<void>(context.expectEq(
                    "synthetic element retains synthetic provenance",
                    Input::Types::ValueProvenance::Synthetic,
                    nativeElement->provenance));
                static_cast<void>(context.expectTrue("native element has no decoder identity", !nativeElement->decoder.isValid()));
            }
        }

        // Verify that duplicate standard keys publish logical edges but retain each source state.
        if(devices.size() == 1)
        {
            const auto firstButton = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "First Button";
                });
            const auto secondButton = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "Second Button";
                });
            const auto firstF18 = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "First F18";
                });
            const auto secondF18 = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "Second F18";
                });
            if(context.expectTrue(
                   "both source key descriptors remain available",
                   firstButton != devices.front().elements.end() && secondButton != devices.front().elements.end()))
            {
                const Input::Types::ElementId firstButtonId = firstButton->id;
                const Input::Types::ElementId secondButtonId = secondButton->id;
                const Input::Types::DeviceId logicalDevice = devices.front().id;

                static_cast<void>(context.expectTrue("first source key press publishes", firstSource.setAbsoluteValue(firstButtonId, true).ok()));
                if(context.expectTrue("first aggregate key press captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectTrue("standard key is active", frame.isDown(Input::Standard::Key::A)));
                    static_cast<void>(context.expectTrue("logical device key is active", frame.isDown(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(
                        context.expectTrue("first source press creates an aggregate edge", frame.wasPressed(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectEq(
                        "one aggregate press is counted",
                        std::uint32_t{1},
                        frame.pressCount(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectEq("one aggregate event is published", std::size_t{1}, frame.events().size()));
                    static_cast<void>(context.expectTrue("first source state remains available", frame.state(firstButtonId) != nullptr));
                }

                static_cast<void>(context.expectTrue("second source key press publishes", secondSource.setAbsoluteValue(secondButtonId, true).ok()));
                if(context.expectTrue("overlapping aggregate key press captures", input.capture(frame).ok()))
                {
                    static_cast<void>(
                        context.expectTrue("overlapping source keeps key active", frame.isDown(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectFalse(
                        "overlapping source does not create another press",
                        frame.wasPressed(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectTrue("overlapping source transitions are folded", frame.events().empty()));
                    static_cast<void>(context.expectTrue("second source state remains available", frame.state(secondButtonId) != nullptr));
                }

                static_cast<void>(context.expectTrue("first source key release publishes", firstSource.setAbsoluteValue(firstButtonId, false).ok()));
                if(context.expectTrue("partial aggregate key release captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectTrue("second source keeps key active", frame.isDown(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectFalse(
                        "partial release does not release aggregate key",
                        frame.wasReleased(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectTrue("partial release is folded", frame.events().empty()));
                }

                static_cast<void>(
                    context.expectTrue("second source key release publishes", secondSource.setAbsoluteValue(secondButtonId, false).ok()));
                if(context.expectTrue("final aggregate key release captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectFalse("standard key is inactive", frame.isDown(Input::Standard::Key::A)));
                    static_cast<void>(context.expectTrue(
                        "last source release creates one aggregate edge",
                        frame.wasReleased(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectEq(
                        "one aggregate release is counted",
                        std::uint32_t{1},
                        frame.releaseCount(logicalDevice, Input::Standard::Key::A)));
                    static_cast<void>(context.expectEq("one aggregate release event is published", std::size_t{1}, frame.events().size()));
                }
            }

            if(context.expectTrue(
                   "both HID-only key descriptors remain available",
                   firstF18 != devices.front().elements.end() && secondF18 != devices.front().elements.end()))
            {
                const Input::Types::ElementId firstF18Id = firstF18->id;
                const Input::Types::ElementId secondF18Id = secondF18->id;
                const Input::Types::DeviceId logicalDevice = devices.front().id;
                const Input::Types::ControlIdentity f18{.hid = Input::Types::HidControlId{.usagePage = 0x07, .usage = 0x6D}};

                static_cast<void>(context.expectTrue("first backend F18 press publishes", firstSource.setAbsoluteValue(firstF18Id, true).ok()));
                if(context.expectTrue("HID-only F18 aggregate press captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectTrue("HID-only identity reports active", frame.isDown(logicalDevice, f18)));
                    static_cast<void>(context.expectTrue("HID-only identity reports press", frame.wasPressed(logicalDevice, f18)));
                    static_cast<void>(context.expectEq("HID-only press has one logical event", std::size_t{1}, frame.events().size()));
                    static_cast<void>(context.expectTrue("first source F18 state remains available", frame.state(firstF18Id) != nullptr));
                }

                static_cast<void>(context.expectTrue("second backend F18 press publishes", secondSource.setAbsoluteValue(secondF18Id, true).ok()));
                if(context.expectTrue("overlapping HID-only F18 press captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectTrue("second source keeps logical F18 active", frame.isDown(logicalDevice, f18)));
                    static_cast<void>(context.expectFalse("overlapping F18 source does not press twice", frame.wasPressed(logicalDevice, f18)));
                    static_cast<void>(context.expectTrue("overlapping HID-only transition is folded", frame.events().empty()));
                    static_cast<void>(context.expectTrue("second source F18 state remains available", frame.state(secondF18Id) != nullptr));
                }

                static_cast<void>(context.expectTrue("first backend F18 release publishes", firstSource.setAbsoluteValue(firstF18Id, false).ok()));
                if(context.expectTrue("partial HID-only F18 release captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectTrue("second source keeps logical F18 active", frame.isDown(logicalDevice, f18)));
                    static_cast<void>(context.expectFalse("partial F18 release does not release logically", frame.wasReleased(logicalDevice, f18)));
                    static_cast<void>(context.expectTrue("partial HID-only release is folded", frame.events().empty()));
                }

                static_cast<void>(context.expectTrue("second backend F18 release publishes", secondSource.setAbsoluteValue(secondF18Id, false).ok()));
                if(context.expectTrue("final HID-only F18 release captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectFalse("HID-only identity reports inactive", frame.isDown(logicalDevice, f18)));
                    static_cast<void>(context.expectTrue("last F18 source creates logical release", frame.wasReleased(logicalDevice, f18)));
                    static_cast<void>(context.expectEq("HID-only release has one logical event", std::size_t{1}, frame.events().size()));
                }
            }
        }

        if(devices.size() == 1)
        {
            const auto firstTrigger = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "First Trigger";
                });
            const auto secondTrigger = std::find_if(
                devices.front().elements.begin(),
                devices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "Second Trigger";
                });
            if(context.expectTrue(
                   "both backend trigger descriptors remain available",
                   firstTrigger != devices.front().elements.end() && secondTrigger != devices.front().elements.end()))
            {
                const Input::Types::ElementId firstTriggerId = firstTrigger->id;
                const Input::Types::ElementId secondTriggerId = secondTrigger->id;
                static_cast<void>(
                    context.expectTrue("first backend trigger baseline publishes", firstSource.setAbsoluteValue(firstTriggerId, 0.25F).ok()));
                static_cast<void>(
                    context.expectTrue("second backend trigger baseline publishes", secondSource.setAbsoluteValue(secondTriggerId, 0.75F).ok()));
                if(context.expectTrue("numeric source baseline captures", input.capture(frame).ok()))
                {
                    static_cast<void>(context.expectTrue("first registered backend remains selected", frame.events().empty()));

                    static_cast<void>(
                        context.expectTrue("selected trigger update publishes", firstSource.setAbsoluteValue(firstTriggerId, 0.5F).ok()));
                    static_cast<void>(context.expectTrue("unselected trigger invalidation publishes", secondSource.invalidate(secondTriggerId).ok()));
                    if(context.expectTrue("numeric source update captures", input.capture(frame).ok()))
                    {
                        std::uint64_t selectedSequence = 0;
                        std::uint64_t unselectedSequence = 0;
                        for(const Input::Types::Event &event : frame.sourceEvents())
                        {
                            const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data);
                            if(elementEvent == nullptr)
                            {
                                continue;
                            }
                            if(elementEvent->id == firstTriggerId && event.kind == Input::Types::EventKind::ElementChanged)
                            {
                                selectedSequence = event.sequence;
                            }
                            else if(elementEvent->id == secondTriggerId && event.kind == Input::Types::EventKind::ElementInvalidated)
                            {
                                unselectedSequence = event.sequence;
                            }
                        }

                        const Input::Types::Event *logicalTriggerEvent = nullptr;
                        for(const Input::Types::Event &event : frame.events())
                        {
                            const auto *valueEvent = std::get_if<Input::Types::ControlValueEvent>(&event.data);
                            if(valueEvent != nullptr && valueEvent->identity.standard == Input::Standard::Gamepad::LeftTrigger)
                            {
                                logicalTriggerEvent = &event;
                                break;
                            }
                        }
                        static_cast<void>(context.expectTrue(
                            "the unselected source reports after the selected source",
                            selectedSequence != 0 && unselectedSequence > selectedSequence));
                        static_cast<void>(context.expectTrue(
                            "logical value keeps the selected source sequence",
                            logicalTriggerEvent != nullptr && logicalTriggerEvent->sequence == selectedSequence));
                    }
                }
            }
        }

        static_cast<void>(context.expectTrue("decoder submits the group", probe->submitted()));
        static_cast<void>(context.expectTrue("decoder adds shared controls", probe->sharedElementsAdded()));
        static_cast<void>(context.expectEq("group proposal succeeds", Status::Code::Success, probe->groupStatus()));

        // Add a source after grouping and submit it before the existing identity owner.
        if(!context.expectTrue("third grouping source attaches", thirdSource.attach(input).ok()))
        {
            return;
        }
        const Input::Types::SyntheticDeviceDescription thirdDescription{
            .name = "Third Source",
            .persistentKey = "test:source:third",
            .elements = {{
                .name = "Third Button",
                .persistentKey = "third-button",
                .kind = Input::Types::ValueKind::Boolean,
            }},
        };
        const auto thirdDevice = thirdSource.addDevice(thirdDescription);
        if(!context.expectEq("third source device registration status", Status::Code::Success, thirdDevice.status().code()))
        {
            return;
        }
        if(!context.expectTrue("late source regrouping capture succeeds", input.capture(frame).ok()))
        {
            return;
        }

        const auto regroupedDevicesResult = input.devices();
        if(!context.expectTrue("regrouped device descriptors query", regroupedDevicesResult.ok()))
        {
            return;
        }
        const std::span<const Input::Types::DeviceInfo> regroupedDevices = regroupedDevicesResult.value();
        static_cast<void>(context.expectEq("late source remains one logical device", std::size_t{1}, regroupedDevices.size()));
        if(regroupedDevices.size() == 1)
        {
            static_cast<void>(context.expectEq("the established device ID remains canonical", firstDevice.value(), regroupedDevices.front().id));
            static_cast<void>(context.expectEq("all three sources remain visible", std::size_t{3}, regroupedDevices.front().sources.size()));
            const std::size_t sharedElementCount = static_cast<std::size_t>(std::count_if(
                regroupedDevices.front().elements.begin(),
                regroupedDevices.front().elements.end(),
                [](const Input::Types::ElementInfo &element)
                {
                    return element.name == "Shared decoded button";
                }));
            static_cast<void>(context.expectEq("late grouping keeps one shared decoded control", std::size_t{1}, sharedElementCount));
        }
        static_cast<void>(context.expectTrue("decoder submits the reordered group", probe->regrouped()));
        static_cast<void>(context.expectEq("reordered group proposal succeeds", Status::Code::Success, probe->regroupStatus()));

        if(!context.expectTrue("first source detaches", firstSource.detach().ok()))
        {
            return;
        }
        const auto remainingDevicesResult = input.devices();
        if(context.expectTrue("remaining grouped device descriptors query", remainingDevicesResult.ok()))
        {
            const std::span<const Input::Types::DeviceInfo> remainingDevices = remainingDevicesResult.value();
            static_cast<void>(context.expectEq("two sources remain grouped", std::size_t{1}, remainingDevices.size()));
            if(remainingDevices.size() == 1)
            {
                static_cast<void>(context.expectEq(
                    "shared control survives one source removal",
                    std::size_t{1},
                    static_cast<std::size_t>(std::count_if(
                        remainingDevices.front().elements.begin(),
                        remainingDevices.front().elements.end(),
                        [](const Input::Types::ElementInfo &element)
                        {
                            return element.name == "Shared decoded button";
                        }))));
            }
        }
        static_cast<void>(context.expectTrue("second source detaches", secondSource.detach().ok()));
        static_cast<void>(context.expectTrue("third source detaches", thirdSource.detach().ok()));
        static_cast<void>(context.expectTrue("grouping system closes", input.close().ok()));
    }

    void testDescriptorViewStability(TestSupport::Context &context)
    {
        Input::System input;
        auto decoder = std::make_unique<DescriptorViewProbe>();
        DescriptorViewProbe *probe = decoder.get();
        if(!context.expectTrue("descriptor probe registers", input.addDecoder("descriptor-view-probe", std::move(decoder)).ok()) ||
           !context.expectTrue("descriptor view system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("descriptor view source attaches", source.attach(input).ok()))
        {
            return;
        }

        constexpr std::array deviceNames{
            std::string_view{"Descriptor Device A"},
            std::string_view{"Descriptor Device B"},
            std::string_view{"Descriptor Device C"},
            std::string_view{"Descriptor Device D"},
        };
        std::array<Input::Types::DeviceId, deviceNames.size()> devices{};
        for(std::size_t index = 0; index < deviceNames.size(); ++index)
        {
            const std::string key = "descriptor-view:" + std::to_string(index);
            const Input::Types::SyntheticDeviceDescription description{
                .name = std::string{deviceNames[index]},
                .persistentKey = key,
                .elements = {{
                    .name = "Descriptor Vector",
                    .persistentKey = "vector-" + std::to_string(index),
                    .kind = Input::Types::ValueKind::Vector2F32,
                    .components = {{.index = 0, .name = "Horizontal component name"}, {.index = 1, .name = "Vertical component name"}},
                }},
            };
            const auto added = source.addDevice(description);
            if(!context.expectTrue("descriptor test device registers", added.ok()))
            {
                return;
            }
            devices[index] = added.value();
            if(index == 1)
            {
                Input::Types::Frame frame;
                if(!context.expectTrue("initial descriptor capture succeeds", input.capture(frame).ok()))
                {
                    return;
                }
            }
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("descriptor capture after vector growth succeeds", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("source and element views survive record-vector growth", probe->descriptorsRemainValid()));

        if(!context.expectTrue("descriptor test device removal succeeds", source.removeDevice(devices.front()).ok()) ||
           !context.expectTrue("removed descriptor capture succeeds", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("removed source descriptor remains valid", probe->sawSourceRemoval()));
        static_cast<void>(context.expectTrue("removed element descriptor remains valid", probe->sawElementRemoval()));
        static_cast<void>(context.expectTrue("all removal views remain valid", probe->descriptorsRemainValid()));
        static_cast<void>(context.expectTrue("descriptor view source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("descriptor view system closes", input.close().ok()));
    }
} // namespace GameWIP::Test::InputGroupTests
