/// @file decoder_visibility_test.cpp
/// @brief Tests decoder-owned visibility for backend controls.

#include "validation/tests/input/decoder_visibility_test.h"
#include "validation/tests/input/input_configuration.h"

#include "input/decoder.h"
#include "input/input.h"
#include "input/synthetic.h"
#include "test_support/test_support.h"

#include <algorithm>
#include <memory>
#include <variant>

namespace GameWIP::Test::InputVisibilityTests
{
    namespace Input = GameWIP::Input;
    namespace InputTest = GameWIP::Test::InputTests;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    namespace
    {
        class VisibilityProbe final : public Input::Decoder
        {
        public:
            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &writer) noexcept override
            {
                // Retain backend references from the descriptor batch.
                for(const Input::ElementChangeView &change : batch.elements)
                {
                    if(change.change != Input::DescriptorChange::Added)
                    {
                        continue;
                    }

                    if(change.descriptor.name == "Hidden Control")
                    {
                        hidden_ = change.element;
                    }
                    else if(change.descriptor.name == "Visible Control")
                    {
                        visible_ = change.element;
                    }
                }

                // Apply requested visibility changes on a value observation.
                for(const Input::ObservationView &observation : batch.observations)
                {
                    if(suppressRequested_ && !suppressionApplied_ && observation.element == hidden_)
                    {
                        const auto result = writer.suppressElement(hidden_);
                        suppressionStatus_ = result.status().code();
                        suppressionApplied_ = result.ok();
                    }
                    if(restoreRequested_ && !restorationApplied_ && observation.element == visible_)
                    {
                        const auto result = writer.restoreElement(hidden_);
                        restorationStatus_ = result.status().code();
                        restorationApplied_ = result.ok();
                    }
                    if(discontinuityRequested_ && !discontinuityMarked_)
                    {
                        const auto result = writer.markDiscontinuity();
                        discontinuityStatus_ = result.status().code();
                        discontinuityMarked_ = result.ok();
                    }
                }

                return Status::Result<void>::success();
            }

            void requestSuppression() noexcept
            {
                suppressRequested_ = true;
            }

            void requestRestoration() noexcept
            {
                restoreRequested_ = true;
            }

            void requestDiscontinuity() noexcept
            {
                discontinuityRequested_ = true;
            }

            [[nodiscard]] Input::BackendElementRef hiddenElement() const noexcept
            {
                return hidden_;
            }

            [[nodiscard]] Status::Code suppressionStatus() const noexcept
            {
                return suppressionStatus_;
            }

            [[nodiscard]] Status::Code restorationStatus() const noexcept
            {
                return restorationStatus_;
            }

            [[nodiscard]] Status::Code discontinuityStatus() const noexcept
            {
                return discontinuityStatus_;
            }

        private:
            // Backend control references
            Input::BackendElementRef hidden_{};
            Input::BackendElementRef visible_{};

            // Requested and completed operations
            Status::Code suppressionStatus_ = Status::Code::Unknown;
            Status::Code restorationStatus_ = Status::Code::Unknown;
            Status::Code discontinuityStatus_ = Status::Code::Unknown;
            bool suppressRequested_ = false;
            bool suppressionApplied_ = false;
            bool restoreRequested_ = false;
            bool restorationApplied_ = false;
            bool discontinuityRequested_ = false;
            bool discontinuityMarked_ = false;
        };

        [[nodiscard]] bool hasElementEvent(const Input::Types::Frame &frame, Input::Types::ElementId id)
        {
            return std::any_of(
                frame.events().begin(),
                frame.events().end(),
                [id](const Input::Types::Event &event)
                {
                    const auto *element = std::get_if<Input::Types::ElementEvent>(&event.data);
                    return element != nullptr && element->id == id;
                });
        }
    } // namespace

    void testControlVisibility(TestSupport::Context &context)
    {
        // Register the decoder before opening the session.
        Input::System input;
        auto decoder = std::make_unique<VisibilityProbe>();
        VisibilityProbe *probe = decoder.get();
        if(!context.expectTrue("visibility decoder registers", input.addDecoder("visibility-probe", std::move(decoder)).ok()))
        {
            return;
        }
        if(!context.expectTrue("visibility system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("visibility source attaches", source.attach(input).ok()))
        {
            return;
        }

        // Add one control to hide and one to trigger decoder callbacks.
        const Input::Types::SyntheticDeviceDescription description{
            .name = "Visibility Test Device",
            .persistentKey = "test:visibility-device",
            .elements =
                {
                    {
                        .name = "Hidden Control",
                        .persistentKey = "hidden",
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                    {
                        .name = "Visible Control",
                        .persistentKey = "visible",
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                },
        };
        const auto device = source.addDevice(description);
        if(!context.expectTrue("visibility test device adds", device.ok()))
        {
            return;
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("initial visibility frame captures", input.capture(frame).ok()))
        {
            return;
        }

        const auto devices = input.devices();
        if(!context.expectTrue("visibility descriptors query", devices.ok()))
        {
            return;
        }

        const Input::Types::ElementInfo *hidden = Input::Query::findElementByPersistentKey(devices.value(), "hidden", device.value());
        const Input::Types::ElementInfo *visible = Input::Query::findElementByPersistentKey(devices.value(), "visible", device.value());
        if(!context.expectTrue("visibility controls resolve", hidden != nullptr && visible != nullptr && probe->hiddenElement().isValid()))
        {
            return;
        }
        const Input::Types::ElementId hiddenId = hidden->id;
        const Input::Types::ElementId visibleId = visible->id;

        // Suppress a control after it reports in the same capture interval.
        probe->requestSuppression();
        static_cast<void>(context.expectTrue("suppressed control observation publishes", source.setAbsoluteValue(hiddenId, true).ok()));
        if(!context.expectTrue("suppression frame captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("decoder suppression proposal succeeds", Status::Code::Success, probe->suppressionStatus()));
        static_cast<void>(context.expectTrue("suppressed element is absent from frame state", frame.state(hiddenId) == nullptr));
        static_cast<void>(context.expectFalse("suppressed element event is hidden", hasElementEvent(frame, hiddenId)));

        const auto suppressedDevices = input.devices();
        if(!context.expectTrue("suppressed descriptors query", suppressedDevices.ok()))
        {
            return;
        }
        const Input::Types::DeviceInfo *suppressedDevice = Input::Query::findDevice(suppressedDevices.value(), device.value());
        static_cast<void>(context.expectTrue(
            "suppressed descriptor is absent",
            suppressedDevice != nullptr && suppressedDevice->elements.size() == 1 && suppressedDevice->elements.front().id == visibleId));

        // Restore the control from a separate visible observation.
        probe->requestRestoration();
        static_cast<void>(context.expectTrue("visible trigger observation publishes", source.setAbsoluteValue(visibleId, true).ok()));
        if(!context.expectTrue("restoration frame captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("decoder restoration proposal succeeds", Status::Code::Success, probe->restorationStatus()));
        const Input::Types::ElementState *restoredState = frame.state(hiddenId);
        static_cast<void>(context.expectTrue(
            "restored element returns with unknown state",
            restoredState != nullptr && restoredState->validity == Input::Types::ValueValidity::Unknown));

        const auto restoredDevices = input.devices();
        if(!context.expectTrue("restored descriptors query", restoredDevices.ok()))
        {
            return;
        }
        const Input::Types::DeviceInfo *restoredDevice = Input::Query::findDevice(restoredDevices.value(), device.value());
        static_cast<void>(context.expectTrue("restored descriptor is visible", restoredDevice != nullptr && restoredDevice->elements.size() == 2));

        // Verify restored controls accept values and decoder discontinuities reach the frame.
        probe->requestDiscontinuity();
        static_cast<void>(context.expectTrue("restored control accepts values", source.setAbsoluteValue(hiddenId, false).ok()));
        if(!context.expectTrue("discontinuity frame captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("decoder discontinuity proposal succeeds", Status::Code::Success, probe->discontinuityStatus()));
        static_cast<void>(context.expectTrue("restored element event is visible", hasElementEvent(frame, hiddenId)));
        static_cast<void>(context.expectTrue("decoder discontinuity reaches frame", frame.discontinuity()));

        static_cast<void>(context.expectTrue("visibility source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("visibility system closes", input.close().ok()));
    }
} // namespace GameWIP::Test::InputVisibilityTests
