/// @file decoder_failure_test.cpp
/// @brief Tests structured Input decoder failure records.

#include "validation/tests/input/decoder_failure_test.h"
#include "validation/tests/input/input_configuration.h"

#include "input/decoder.h"
#include "input/input.h"
#include "input/synthetic.h"
#include "test_support/test_support.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GameWIP::Test::InputFailureTests
{
    namespace Input = GameWIP::Input;
    namespace InputTest = GameWIP::Test::InputTests;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    namespace
    {
        class FailFirstStartDecoder final : public Input::Decoder
        {
        public:
            [[nodiscard]] Status::Result<void> start() noexcept override
            {
                if(startCount_++ == 0)
                {
                    return Status::Result<void>::failure(Status::Status::withDiagnostic(Status::Code::InvalidData, "decoder startup probe failure"));
                }
                return Status::Result<void>::success();
            }

            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &, Input::DecoderWriter &) noexcept override
            {
                return Status::Result<void>::success();
            }

        private:
            std::uint32_t startCount_ = 0;
        };

        class FailBatchDecoder final : public Input::Decoder
        {
        public:
            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &) noexcept override
            {
                if(!batch.observations.empty())
                {
                    return Status::Result<void>::failure(Status::Status::withDiagnostic(Status::Code::InvalidData, "decoder batch probe failure"));
                }
                return Status::Result<void>::success();
            }
        };

        class FailWriterDecoder final : public Input::Decoder
        {
        public:
            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &writer) noexcept override
            {
                if(batch.observations.empty())
                {
                    return Status::Result<void>::success();
                }

                static_cast<void>(writer.markDiscontinuity());
                static_cast<void>(writer.markDiscontinuity());
                return Status::Result<void>::success();
            }
        };

        class InvalidValueDecoder final : public Input::Decoder
        {
        public:
            explicit InvalidValueDecoder(std::string persistentKey)
                : persistentKey_(std::move(persistentKey))
            {
            }

            [[nodiscard]] Status::Result<void> processBatch(const Input::DecoderBatchView &batch, Input::DecoderWriter &writer) noexcept override
            {
                if(!elementAdded_)
                {
                    for(const Input::SourceChangeView &change : batch.sources)
                    {
                        if(change.change == Input::DescriptorChange::Removed || change.descriptor.persistentKey != persistentKey_)
                        {
                            continue;
                        }

                        const Input::DecodedElementDescriptor descriptor{
                            .name = "Decoder Probe",
                            .persistentKey = "decoder-probe",
                            .kind = Input::Types::ValueKind::Boolean,
                        };
                        const auto added = writer.addElement(change.source, "probe", descriptor);
                        if(!added.ok())
                        {
                            return added;
                        }

                        source_ = change.source;
                        elementAdded_ = true;
                        break;
                    }
                }

                const bool sourceObserved = std::any_of(
                    batch.observations.begin(),
                    batch.observations.end(),
                    [this](const Input::ObservationView &observation)
                    {
                        return observation.element.source == source_;
                    });
                if(elementAdded_ && sourceObserved)
                {
                    const Input::Types::Value invalidValue{std::int64_t{1}};
                    const auto report = writer.report(source_, "probe", invalidValue);
                    if(!report.ok())
                    {
                        return report;
                    }
                }

                return Status::Result<void>::success();
            }

        private:
            std::string persistentKey_{};
            Input::BackendSourceRef source_{};
            bool elementAdded_ = false;
        };

        [[nodiscard]] const Input::Types::DecoderFailureInfo *findFailure(
            std::span<const Input::Types::DecoderFailureInfo> failures,
            std::string_view decoderId)
        {
            const auto found = std::find_if(
                failures.begin(),
                failures.end(),
                [decoderId](const Input::Types::DecoderFailureInfo &failure)
                {
                    return failure.decoderId == decoderId;
                });
            return found == failures.end() ? nullptr : &*found;
        }
    } // namespace

    void testDecoderFailures(TestSupport::Context &context)
    {
        // Register failures from all three decoder stages.
        Input::System input;
        if(!context.expectTrue(
               "startup failure decoder registers",
               input.addDecoder("start-failure", std::make_unique<FailFirstStartDecoder>()).ok()))
        {
            return;
        }
        if(!context.expectTrue("callback failure decoder registers", input.addDecoder("callback-failure", std::make_unique<FailBatchDecoder>()).ok()))
        {
            return;
        }
        const Input::DecoderOptions writerOptions{.maximumProposals = 1};
        if(!context.expectTrue(
               "writer failure decoder registers",
               input.addDecoder("writer-failure", std::make_unique<FailWriterDecoder>(), writerOptions).ok()))
        {
            return;
        }
        if(!context.expectTrue("decoder failure session opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        // Startup errors are queryable without aborting Input open.
        const auto startFailures = input.decoderFailures();
        if(!context.expectTrue("startup failure query succeeds", startFailures.ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("startup failure is recorded once", std::size_t{1}, startFailures.value().size()));
        const Input::Types::DecoderFailureInfo *startFailure = findFailure(startFailures.value(), "start-failure");
        static_cast<void>(context.expectTrue("startup failure record exists", startFailure != nullptr));
        if(startFailure != nullptr)
        {
            static_cast<void>(context.expectEq("startup failure stage is retained", Input::Types::DecoderFailureStage::Start, startFailure->stage));
            static_cast<void>(context.expectEq("startup status is retained", Status::Code::InvalidData, startFailure->status.code()));
            const Status::Diagnostic *diagnostic = startFailure->status.diagnostic();
            static_cast<void>(context.expectTrue(
                "startup diagnostic is retained",
                diagnostic != nullptr && diagnostic->message == "decoder startup probe failure"));
        }

        // A backend observation triggers both callback and writer failures.
        Input::Synthetic::Source source;
        if(!context.expectTrue("decoder failure source attaches", source.attach(input).ok()))
        {
            return;
        }
        const Input::Types::SyntheticDeviceDescription description{
            .name = "Decoder Failure Test Device",
            .persistentKey = "test:decoder-failure-device",
            .elements = {{
                .name = "Button",
                .persistentKey = "button",
                .kind = Input::Types::ValueKind::Boolean,
            }},
        };
        const auto device = source.addDevice(description);
        if(!context.expectTrue("decoder failure test device adds", device.ok()))
        {
            return;
        }
        const auto deviceInfo = input.findDevice(device.value());
        if(!context.expectTrue("decoder failure test descriptor resolves", deviceInfo.ok() && !deviceInfo.value()->elements.empty()))
        {
            return;
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("initial decoder failure frame captures", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue(
            "decoder failure observation publishes",
            source.setAbsoluteValue(deviceInfo.value()->elements.front().id, Input::Types::Value{true}).ok()));
        if(!context.expectTrue("decoder failure capture remains successful", input.capture(frame).ok()))
        {
            return;
        }

        // Preserve the exact callback and writer causes for the session.
        const auto failures = input.decoderFailures();
        if(!context.expectTrue("failure query succeeds after capture", failures.ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("one record is retained per failed decoder", std::size_t{3}, failures.value().size()));
        const Input::Types::DecoderFailureInfo *callbackFailure = findFailure(failures.value(), "callback-failure");
        const Input::Types::DecoderFailureInfo *writerFailure = findFailure(failures.value(), "writer-failure");
        static_cast<void>(context.expectTrue("callback failure record exists", callbackFailure != nullptr));
        static_cast<void>(context.expectTrue("writer failure record exists", writerFailure != nullptr));
        if(callbackFailure != nullptr)
        {
            static_cast<void>(
                context.expectEq("callback failure stage is retained", Input::Types::DecoderFailureStage::ProcessBatch, callbackFailure->stage));
            static_cast<void>(context.expectEq("callback failure status is retained", Status::Code::InvalidData, callbackFailure->status.code()));
        }
        if(writerFailure != nullptr)
        {
            static_cast<void>(context.expectEq("writer failure stage is retained", Input::Types::DecoderFailureStage::Writer, writerFailure->stage));
            static_cast<void>(context.expectEq("writer failure status is retained", Status::Code::SizeLimitExceeded, writerFailure->status.code()));
        }

        const auto health = input.health();
        static_cast<void>(context.expectTrue("decoder failure health query succeeds", health.ok()));
        if(health.ok())
        {
            static_cast<void>(context.expectEq("health counts each failed decoder", std::uint64_t{3}, health.value().totalDecoderFailures));
        }

        static_cast<void>(context.expectTrue("decoder failure source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("decoder failure session closes", input.close().ok()));
        static_cast<void>(context.expectEq("closed failure query reports NotOpen", Status::Code::NotOpen, input.decoderFailures().status().code()));

        // A new open session starts with an empty failure list.
        if(!context.expectTrue("second decoder failure session opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }
        const auto reopenedFailures = input.decoderFailures();
        static_cast<void>(context.expectTrue("reopened failure query succeeds", reopenedFailures.ok()));
        if(reopenedFailures.ok())
        {
            static_cast<void>(context.expectTrue("failure records reset on reopen", reopenedFailures.value().empty()));
        }
        static_cast<void>(context.expectTrue("reopened decoder failure session closes", input.close().ok()));
    }

    void testInvalidReportDetails(TestSupport::Context &context)
    {
        // Register one invalid-value probe per device; two target the first device to verify aggregation.
        constexpr std::size_t maximumDetails = 256;
        constexpr std::size_t deviceCount = maximumDetails + 1;
        Input::System input;
        for(std::size_t index = 0; index < deviceCount; ++index)
        {
            const std::string persistentKey = "synthetic:test:invalid-report-device:" + std::to_string(index);
            const std::size_t decoderCopies = index == 0 ? 2 : 1;
            for(std::size_t copy = 0; copy < decoderCopies; ++copy)
            {
                const std::string decoderId = "invalid-value-" + std::to_string(index) + "-" + std::to_string(copy);
                if(!context.expectTrue(
                       "invalid report decoder registers",
                       input.addDecoder(decoderId, std::make_unique<InvalidValueDecoder>(persistentKey)).ok()))
                {
                    return;
                }
            }
        }
        if(!context.expectTrue("invalid report session opens", input.open(InputTest::configurationWithoutNativeBackends()).ok()))
        {
            return;
        }

        Input::Synthetic::Source source;
        if(!context.expectTrue("invalid report source attaches", source.attach(input).ok()))
        {
            return;
        }

        // Create enough independent sources to exercise the session detail limit.
        std::vector<Input::Types::ElementId> triggerIds;
        triggerIds.reserve(deviceCount);
        for(std::size_t index = 0; index < deviceCount; ++index)
        {
            const std::string persistentKey = "test:invalid-report-device:" + std::to_string(index);
            const Input::Types::SyntheticDeviceDescription description{
                .name = "Invalid Report Test Device",
                .persistentKey = persistentKey,
                .elements = {{
                    .name = "Trigger",
                    .persistentKey = "trigger",
                    .kind = Input::Types::ValueKind::Boolean,
                }},
            };
            const auto device = source.addDevice(description);
            if(!context.expectTrue("invalid report device adds", device.ok()))
            {
                return;
            }

            const auto deviceInfo = input.findDevice(device.value());
            if(!context.expectTrue("invalid report descriptor resolves", deviceInfo.ok() && !deviceInfo.value()->elements.empty()))
            {
                return;
            }
            triggerIds.push_back(deviceInfo.value()->elements.front().id);
        }

        Input::Types::Frame frame;
        if(!context.expectTrue("invalid report baseline capture succeeds", input.capture(frame).ok()))
        {
            return;
        }
        static_cast<void>(context.expectTrue("invalid report trigger publishes", source.setAbsoluteValue(triggerIds.front(), true).ok()));
        static_cast<void>(context.expectTrue("invalid decoded report does not stop capture", input.capture(frame).ok()));
        const Input::Types::Value *capturedTrigger = frame.value(triggerIds.front());
        static_cast<void>(context.expectTrue(
            "backend value remains available after decoder failure",
            capturedTrigger != nullptr && *capturedTrigger == Input::Types::Value{true}));

        const auto firstFailures = input.invalidReportFailures();
        if(!context.expectTrue("invalid report details query succeeds", firstFailures.ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("repeated invalid reasons share one detail", std::size_t{1}, firstFailures.value().size()));
        if(!firstFailures.value().empty())
        {
            const Input::Types::InvalidReportFailureInfo &failure = firstFailures.value().front();
            static_cast<void>(context.expectEq("invalid report code is retained", Status::Code::InvalidArgument, failure.status.code()));
            static_cast<void>(context.expectEq(
                "invalid report context explains the rejection",
                std::string_view{"Value kind does not match the element descriptor."},
                failure.context));
            static_cast<void>(context.expectTrue("invalid report backend is known", failure.backend.has_value()));
            if(failure.backend.has_value())
            {
                static_cast<void>(
                    context.expectEq("invalid report is associated with its backend", Input::Types::BackendKind::Synthetic, *failure.backend));
            }
            static_cast<void>(context.expectEq("repeated invalid reports are counted", std::uint64_t{2}, failure.occurrences));
        }

        const auto health = input.health();
        static_cast<void>(context.expectTrue("invalid report health query succeeds", health.ok()));
        if(health.ok())
        {
            static_cast<void>(
                context.expectEq("health retains the complete invalid report count", std::uint64_t{2}, health.value().totalInvalidReports));
            static_cast<void>(
                context.expectEq("invalid report details were not omitted", std::uint64_t{0}, health.value().totalInvalidReportDetailsOmitted));
        }

        const auto firstDecoderFailures = input.decoderFailures();
        static_cast<void>(context.expectTrue("decoder failure query succeeds", firstDecoderFailures.ok()));
        if(firstDecoderFailures.ok())
        {
            static_cast<void>(context.expectEq("each invalid decoder output is recorded", std::size_t{2}, firstDecoderFailures.value().size()));
            if(!firstDecoderFailures.value().empty())
            {
                static_cast<void>(context.expectEq(
                    "invalid decoder output is a writer failure",
                    Input::Types::DecoderFailureStage::Writer,
                    firstDecoderFailures.value().front().stage));
                static_cast<void>(context.expectEq(
                    "decoder failure retains the rejected value status",
                    Status::Code::InvalidArgument,
                    firstDecoderFailures.value().front().status.code()));
            }
        }

        // Add distinct invalid reasons past the limit while preserving the original borrowed span.
        for(std::size_t index = 1; index < deviceCount; ++index)
        {
            static_cast<void>(context.expectTrue("bounded invalid report trigger publishes", source.setAbsoluteValue(triggerIds[index], true).ok()));
        }
        static_cast<void>(context.expectTrue("bounded invalid report capture remains successful", input.capture(frame).ok()));

        const auto boundedFailures = input.invalidReportFailures();
        if(!context.expectTrue("bounded invalid report details query succeeds", boundedFailures.ok()))
        {
            return;
        }
        static_cast<void>(context.expectEq("invalid report details stay within the limit", maximumDetails, boundedFailures.value().size()));
        static_cast<void>(context.expectEq("borrowed invalid report view remains valid", std::size_t{1}, firstFailures.value().size()));
        if(!firstFailures.value().empty())
        {
            static_cast<void>(
                context.expectEq("borrowed invalid report reason remains stable", std::uint64_t{2}, firstFailures.value().front().occurrences));
        }

        const auto boundedHealth = input.health();
        static_cast<void>(context.expectTrue("bounded invalid report health query succeeds", boundedHealth.ok()));
        if(boundedHealth.ok())
        {
            static_cast<void>(context.expectEq("all invalid reports are counted", std::uint64_t{258}, boundedHealth.value().totalInvalidReports));
            static_cast<void>(context.expectEq(
                "distinct records beyond the limit are counted as omitted",
                std::uint64_t{1},
                boundedHealth.value().totalInvalidReportDetailsOmitted));
        }

        const auto boundedDecoderFailures = input.decoderFailures();
        static_cast<void>(context.expectTrue("bounded decoder failure query succeeds", boundedDecoderFailures.ok()));
        if(boundedDecoderFailures.ok())
        {
            static_cast<void>(context.expectEq("all invalid decoders are recorded", std::size_t{258}, boundedDecoderFailures.value().size()));
        }

        static_cast<void>(context.expectTrue("invalid report source detaches", source.detach().ok()));
        static_cast<void>(context.expectTrue("invalid report session closes", input.close().ok()));
        static_cast<void>(
            context.expectEq("closed invalid report query reports NotOpen", Status::Code::NotOpen, input.invalidReportFailures().status().code()));
    }
} // namespace GameWIP::Test::InputFailureTests
