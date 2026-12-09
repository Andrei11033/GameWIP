/// @file decoder_metadata_test.cpp
/// @brief Tests decoder labels and capability aggregation.

#include "validation/tests/input/decoder_metadata_test.h"
#include "validation/tests/input/input_configuration.h"

#include "input/decoder.h"
#include "input/input.h"
#include "input/synthetic.h"
#include "test_support/test_support.h"

#include <memory>
#include <string_view>

namespace GameWIP::Test::InputMetadataTests
{
    namespace Input = GameWIP::Input;
    namespace InputTest = GameWIP::Test::InputTests;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    namespace
    {
        class MetadataProbe final : public Input::Decoder
        {
        public:
            MetadataProbe(std::string_view displayName, Input::Types::DeviceCategory categories) noexcept
                : metadata_{.displayName = displayName, .categories = categories}
            {
            }

            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &writer) noexcept override
            {
                for(const Input::SourceChangeView &change : batch.sources)
                {
                    if(change.change != Input::DescriptorChange::Added || change.descriptor.name != "Metadata Test Device")
                    {
                        continue;
                    }

                    source_ = change.source;
                    const auto invalid = writer.setDeviceMetadata(source_, {.displayName = std::string_view{"\xC0", 1}});
                    invalidNameStatus_ = invalid.status().code();
                    const auto result = writer.setDeviceMetadata(source_, metadata_);
                    metadataStatus_ = result.status().code();
                }

                if(clearRequested_ && !clearApplied_ && !batch.observations.empty())
                {
                    const auto result = writer.setDeviceMetadata(source_, {});
                    clearStatus_ = result.status().code();
                    clearApplied_ = result.ok();
                }

                return Status::Result<void>::success();
            }

            void requestClear() noexcept
            {
                clearRequested_ = true;
            }

            [[nodiscard]] Input::BackendSourceRef source() const noexcept
            {
                return source_;
            }

            [[nodiscard]] Status::Code invalidNameStatus() const noexcept
            {
                return invalidNameStatus_;
            }

            [[nodiscard]] Status::Code metadataStatus() const noexcept
            {
                return metadataStatus_;
            }

            [[nodiscard]] Status::Code clearStatus() const noexcept
            {
                return clearStatus_;
            }

        private:
            // Metadata contribution
            Input::DeviceMetadataView metadata_{};
            Input::BackendSourceRef source_{};

            // Writer results and requested cleanup
            Status::Code invalidNameStatus_ = Status::Code::Unknown;
            Status::Code metadataStatus_ = Status::Code::Unknown;
            Status::Code clearStatus_ = Status::Code::Unknown;
            bool clearRequested_ = false;
            bool clearApplied_ = false;
        };
    } // namespace

    void testDeviceMetadata(TestSupport::Context &context)
    {
        // Register contributors in the order used to resolve display-name conflicts.
        Input::System input;
        auto firstDecoder = std::make_unique<MetadataProbe>("First label", Input::Types::DeviceCategory::Sensor);
        auto secondDecoder = std::make_unique<MetadataProbe>("Second label", Input::Types::DeviceCategory::TouchSurface);
        MetadataProbe *first = firstDecoder.get();
        MetadataProbe *second = secondDecoder.get();
        if(!context.expectTrue("first metadata decoder registers", input.addDecoder("metadata-first", std::move(firstDecoder)).ok()) ||
           !context.expectTrue("second metadata decoder registers", input.addDecoder("metadata-second", std::move(secondDecoder)).ok()) ||
           !context.expectTrue("metadata system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("metadata source attaches", source.attach(input).ok()))
        {
            return;
        }

        const Input::Types::SyntheticDeviceDescription description{
            .name = "Metadata Test Device",
            .persistentKey = "test:metadata-device",
            .elements = {{
                .name = "Change Trigger",
                .persistentKey = "change-trigger",
                .kind = Input::Types::ValueKind::Boolean,
            }},
        };
        const auto deviceResult = source.addDevice(description);
        if(!context.expectTrue("metadata test device adds", deviceResult.ok()))
        {
            return;
        }

        const auto devicesResult = input.devices();
        if(!context.expectTrue("metadata device descriptors are available", devicesResult.ok()))
        {
            return;
        }

        const Input::Types::DeviceInfo *device = Input::Query::findDevice(devicesResult.value(), deviceResult.value());
        if(!context.expectTrue("metadata device resolves", device != nullptr))
        {
            return;
        }

        static_cast<void>(context.expectTrue("backend name remains unchanged", device->name == "Metadata Test Device"));
        static_cast<void>(context.expectTrue("first decoder label is exposed", device->displayName == "First label"));
        static_cast<void>(context.expectTrue(
            "decoder capabilities are unioned",
            Input::Types::hasCategory(device->categories, Input::Types::DeviceCategory::Sensor) &&
                Input::Types::hasCategory(device->categories, Input::Types::DeviceCategory::TouchSurface)));
        static_cast<void>(context.expectEq("invalid UTF-8 metadata is rejected", Status::Code::EncodingFailed, first->invalidNameStatus()));
        static_cast<void>(context.expectEq("first metadata contribution succeeds", Status::Code::Success, first->metadataStatus()));
        static_cast<void>(context.expectEq("second metadata contribution succeeds", Status::Code::Success, second->metadataStatus()));
        static_cast<void>(
            context.expectTrue("metadata source reference is retained", first->source().isValid() && first->source() == second->source()));

        Input::Types::Frame metadataFrame;
        if(!context.expectTrue("metadata capability frame captures", input.capture(metadataFrame).ok()))
        {
            return;
        }
        std::size_t combinedCategoryCount = 0;
        for(const Input::Types::DeviceState &state :
            metadataFrame.devices(Input::Types::DeviceCategory::Sensor | Input::Types::DeviceCategory::TouchSurface))
        {
            static_cast<void>(state);
            ++combinedCategoryCount;
        }
        static_cast<void>(context.expectEq("category view requires every requested bit", std::size_t{1}, combinedCategoryCount));

        std::size_t allDeviceCount = 0;
        for(const Input::Types::DeviceState &state : metadataFrame.devices(Input::Types::DeviceCategory::None))
        {
            static_cast<void>(state);
            ++allDeviceCount;
        }
        static_cast<void>(context.expectEq("empty category mask includes every device", std::size_t{1}, allDeviceCount));

        const Input::Types::ElementInfo *trigger =
            Input::Query::findElementByPersistentKey(devicesResult.value(), "change-trigger", deviceResult.value());
        if(!context.expectTrue("metadata clear trigger resolves", trigger != nullptr))
        {
            return;
        }

        first->requestClear();
        second->requestClear();
        static_cast<void>(context.expectTrue("metadata clear observation publishes", source.setAbsoluteValue(trigger->id, true).ok()));
        Input::Types::Frame frame;
        if(!context.expectTrue("metadata clear frame captures", input.capture(frame).ok()))
        {
            return;
        }

        const auto clearedDevices = input.devices();
        if(!context.expectTrue("cleared metadata descriptors are available", clearedDevices.ok()))
        {
            return;
        }
        device = Input::Query::findDevice(clearedDevices.value(), deviceResult.value());
        static_cast<void>(context.expectTrue(
            "clearing contributors restores unknown metadata",
            device != nullptr && device->displayName.empty() && device->categories == Input::Types::DeviceCategory::None));
        static_cast<void>(context.expectEq("first metadata contribution clears", Status::Code::Success, first->clearStatus()));
        static_cast<void>(context.expectEq("second metadata contribution clears", Status::Code::Success, second->clearStatus()));

        static_cast<void>(context.expectTrue("metadata source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("metadata system closes", input.close().ok()));
    }
} // namespace GameWIP::Test::InputMetadataTests
