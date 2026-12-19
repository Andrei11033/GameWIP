/// @file decoder_feature_test.cpp
/// @brief Tests bounded asynchronous Feature requests through Input decoders.

#include "validation/tests/input/decoder_feature_test.h"
#include "validation/tests/input/input_configuration.h"

#include "input/decoder.h"
#include "input/synthetic.h"
#include "input/system.h"
#include "test_support/test_support.h"

#include <algorithm>
#include <cstdint>
#include <memory>

namespace GameWIP::Test::InputFeatureTests
{
    namespace Input = GameWIP::Input;
    namespace InputTest = GameWIP::Test::InputTests;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    namespace
    {
        class FeatureRequestProbe final : public Input::Decoder
        {
        public:
            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &writer) noexcept override
            {
                // Request twice from the first source to exercise the configured limit.
                if(!requestAttempted_)
                {
                    const auto source = std::find_if(
                        batch.sources.begin(),
                        batch.sources.end(),
                        [](const Input::SourceChangeView &change)
                        {
                            return change.change == Input::DescriptorChange::Added;
                        });
                    if(source != batch.sources.end())
                    {
                        source_ = source->source;
                        const auto accepted = writer.requestFeatureReport(source_, 1);
                        firstRequestStatus_ = accepted.status().code();
                        if(accepted.ok())
                        {
                            requestId_ = accepted.value();
                        }

                        secondRequestStatus_ = writer.requestFeatureReport(source_, 2).status().code();
                        requestAttempted_ = true;
                    }
                }

                // Retain only the completion summary; callback views are borrowed.
                for(const Input::FeatureReportView &completion : batch.featureReports)
                {
                    if(completion.source != source_)
                    {
                        continue;
                    }

                    ++completionCount_;
                    completionRequestId_ = completion.requestId;
                    completionStatus_ = completion.status.code();
                    completionBytesEmpty_ = completion.bytes.empty();
                }

                return Status::Result<void>::success();
            }

            [[nodiscard]] bool requestAttempted() const noexcept
            {
                return requestAttempted_;
            }

            [[nodiscard]] Status::Code firstRequestStatus() const noexcept
            {
                return firstRequestStatus_;
            }

            [[nodiscard]] Status::Code secondRequestStatus() const noexcept
            {
                return secondRequestStatus_;
            }

            [[nodiscard]] std::uint64_t requestId() const noexcept
            {
                return requestId_;
            }

            [[nodiscard]] std::size_t completionCount() const noexcept
            {
                return completionCount_;
            }

            [[nodiscard]] std::uint64_t completionRequestId() const noexcept
            {
                return completionRequestId_;
            }

            [[nodiscard]] Status::Code completionStatus() const noexcept
            {
                return completionStatus_;
            }

            [[nodiscard]] bool completionBytesEmpty() const noexcept
            {
                return completionBytesEmpty_;
            }

        private:
            // Request state
            Input::BackendSourceRef source_{};
            std::uint64_t requestId_ = 0;
            Status::Code firstRequestStatus_ = Status::Code::Unknown;
            Status::Code secondRequestStatus_ = Status::Code::Unknown;
            bool requestAttempted_ = false;

            // Completion state
            std::uint64_t completionRequestId_ = 0;
            std::size_t completionCount_ = 0;
            Status::Code completionStatus_ = Status::Code::Unknown;
            bool completionBytesEmpty_ = false;
        };
    } // namespace

    void testFeatureRequests(TestSupport::Context &context)
    {
        // Register a decoder with a one-request capacity.
        Input::System input;
        auto decoder = std::make_unique<FeatureRequestProbe>();
        FeatureRequestProbe *probe = decoder.get();
        const Input::DecoderOptions options{
            .featureReports = true,
            .maximumPendingFeatureRequests = 1,
            .maximumFeatureReportBytes = 128,
        };

        const auto registration = input.addDecoder("feature-probe", std::move(decoder), options);
        if(!context.expectEq("Feature decoder registers before open", Status::Code::Success, registration.status().code()))
        {
            return;
        }
        if(!context.expectTrue("Feature request system opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("Feature request source attaches", source.attach(input).ok()))
        {
            return;
        }

        // A synthetic source has no native HID transport, so its request completes as Unsupported.
        const Input::Types::SyntheticDeviceDescription description{
            .name = "Feature Request Device",
            .persistentKey = "test:feature-request-device",
            .elements =
                {
                    {
                        .name = "Test Button",
                        .persistentKey = "button",
                        .kind = Input::Types::ValueKind::Boolean,
                    },
                },
        };
        if(!context.expectTrue("Feature request device adds", source.addDevice(description).ok()))
        {
            return;
        }

        // Capture until the asynchronous completion reaches the decoder.
        Input::Types::Frame frame;
        for(std::size_t capture = 0; capture < 3 && probe->completionCount() == 0; ++capture)
        {
            if(!context.expectTrue("Feature request frame captures", input.capture(frame).ok()))
            {
                return;
            }
        }

        // Check the limit, completion token, and portable failure result.
        static_cast<void>(context.expectTrue("decoder receives the source descriptor", probe->requestAttempted()));
        static_cast<void>(context.expectEq("first Feature request is accepted", Status::Code::Success, probe->firstRequestStatus()));
        static_cast<void>(context.expectEq("request limit rejects the next request", Status::Code::ResourceBusy, probe->secondRequestStatus()));
        static_cast<void>(context.expectEq("unsupported source completes one request", std::size_t{1}, probe->completionCount()));
        static_cast<void>(context.expectEq("completion retains its decoder token", probe->requestId(), probe->completionRequestId()));
        static_cast<void>(context.expectEq("source without HID transport reports Unsupported", Status::Code::Unsupported, probe->completionStatus()));
        static_cast<void>(context.expectTrue("failed Feature completion has no report bytes", probe->completionBytesEmpty()));

        static_cast<void>(context.expectTrue("Feature request source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("Feature request system closes", input.close().ok()));
    }
} // namespace GameWIP::Test::InputFeatureTests
