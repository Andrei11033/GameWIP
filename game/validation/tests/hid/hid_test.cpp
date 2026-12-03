/// @file hid_test.cpp
/// @brief Deterministic HID descriptor and report codec tests.

#include "validation/tests/hid/hid_test.h"

#include "hid/builder.h"
#include "hid/descriptor.h"
#include "hid/report.h"
#include "hid/usage.h"
#include "hid/version.h"
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string_view>
#include <vector>

namespace
{
    namespace HID = GameWIP::HID;
    namespace Status = GameWIP::Status::Types;
    namespace TestSupport = GameWIP::TestSupport;

    constexpr std::array kButtonDescriptor{
        std::byte{0x05}, std::byte{0x01}, // Usage Page (Generic Desktop)
        std::byte{0x09}, std::byte{0x05}, // Usage (Game Pad)
        std::byte{0xA1}, std::byte{0x01}, // Collection (Application)
        std::byte{0x85}, std::byte{0x01}, // Report ID (1)
        std::byte{0x05}, std::byte{0x09}, // Usage Page (Button)
        std::byte{0x19}, std::byte{0x01}, // Usage Minimum (1)
        std::byte{0x29}, std::byte{0x03}, // Usage Maximum (3)
        std::byte{0x15}, std::byte{0x00}, // Logical Minimum (0)
        std::byte{0x25}, std::byte{0x01}, // Logical Maximum (1)
        std::byte{0x75}, std::byte{0x01}, // Report Size (1)
        std::byte{0x95}, std::byte{0x03}, // Report Count (3)
        std::byte{0x81}, std::byte{0x02}, // Input (Data, Variable, Absolute)
        std::byte{0x75}, std::byte{0x05}, // Report Size (5)
        std::byte{0x95}, std::byte{0x01}, // Report Count (1)
        std::byte{0x81}, std::byte{0x03}, // Input (Constant, Variable, Absolute)
        std::byte{0xC0},                  // End Collection
    };

    /// ------------------------------------------------------------
    /// Standards and descriptor parsing
    /// ------------------------------------------------------------

    void testStandardsVersion(TestSupport::Context &context)
    {
        const HID::Types::StandardsVersion version = HID::getStandardsVersion();
        static_cast<void>(context.expectEq("HID Class Definition major version is 1", std::uint16_t{1}, version.classDefinition.major));
        static_cast<void>(context.expectEq("HID Class Definition minor version is 11", std::uint16_t{11}, version.classDefinition.minor));
        static_cast<void>(context.expectEq("HID Usage Tables major version is 1", std::uint16_t{1}, version.usageTables.major));
        static_cast<void>(context.expectEq("HID Usage Tables minor version is 7", std::uint16_t{7}, version.usageTables.minor));
        static_cast<void>(context.expectTrue("Generic Desktop usage page has a name", !HID::usagePageName(0x01).empty()));
        static_cast<void>(context.expectTrue("X axis usage has a name", !HID::usageInfo({.page = 0x01, .id = 0x30}).name.empty()));
        static_cast<void>(context.expectTrue("unknown usage remains numeric", HID::usageInfo({.page = 0xFF00, .id = 0x1234}).name.empty()));
    }

    void testDescriptorParsing(TestSupport::Context &context)
    {
        const auto parsed = HID::parseReportDescriptor(kButtonDescriptor);
        if(!context.expectTrue("valid HID descriptor parses", parsed.ok()))
        {
            return;
        }

        const HID::Types::Descriptor &descriptor = parsed.value();
        static_cast<void>(context.expectTrue("standard descriptor is complete", descriptor.complete));
        static_cast<void>(context.expectTrue("descriptor uses report IDs", descriptor.usesReportIds));
        static_cast<void>(context.expectEq("descriptor has one collection", std::size_t{1}, descriptor.collections.size()));
        static_cast<void>(context.expectEq("descriptor has button and padding fields", std::size_t{2}, descriptor.fields.size()));
        static_cast<void>(context.expectEq("button field begins at bit zero", std::uint64_t{0}, descriptor.fields[0].bitOffset));
        static_cast<void>(context.expectEq("padding follows the button bits", std::uint64_t{3}, descriptor.fields[1].bitOffset));
        static_cast<void>(context.expectTrue("padding field is constant", descriptor.fields[1].flags.constant));
        static_cast<void>(context.expectEq("input report is one payload byte", std::size_t{1}, descriptor.reports[0].byteLength()));

        std::vector<std::byte> incompleteBytes(kButtonDescriptor.begin(), kButtonDescriptor.end());
        incompleteBytes.insert(incompleteBytes.end() - 1, std::byte{0xFC});
        const auto incomplete = HID::parseReportDescriptor(incompleteBytes);
        static_cast<void>(context.expectTrue("reserved descriptor items are retained", incomplete.ok() && !incomplete.value().complete));
        if(incomplete.ok())
        {
            static_cast<void>(context.expectEq("reserved item is retained once", std::size_t{1}, incomplete.value().opaqueItems.size()));
        }

        const std::array truncated{std::byte{0x05}};
        const auto malformed = HID::parseReportDescriptor(truncated);
        static_cast<void>(context.expectEq("truncated descriptor reports InvalidData", Status::Code::InvalidData, malformed.status().code()));
        static_cast<void>(context.expectEq(
            "zero descriptor limit reports SizeLimitExceeded",
            Status::Code::SizeLimitExceeded,
            HID::parseReportDescriptor(kButtonDescriptor, {.maximumDescriptorBytes = 0}).status().code()));
        static_cast<void>(context.expectEq(
            "local range limit applies before the next Main item",
            Status::Code::SizeLimitExceeded,
            HID::parseReportDescriptor(
                std::array{
                    std::byte{0x05}, std::byte{0x01}, // Usage Page (Generic Desktop)
                    std::byte{0x09}, std::byte{0x05}, // Usage (Game Pad)
                    std::byte{0xA1}, std::byte{0x01}, // Collection (Application)
                    std::byte{0x15}, std::byte{0x00}, // Logical Minimum (0)
                    std::byte{0x25}, std::byte{0x01}, // Logical Maximum (1)
                    std::byte{0x75}, std::byte{0x01}, // Report Size (1)
                    std::byte{0x95}, std::byte{0x02}, // Report Count (2)
                    std::byte{0x09}, std::byte{0x01}, // Usage (1)
                    std::byte{0x09}, std::byte{0x02}, // Usage (2)
                    std::byte{0x81}, std::byte{0x02}, // Input (Data, Variable, Absolute)
                    std::byte{0xC0},                  // End Collection
                },
                {.maximumLocalRanges = 1})
                .status()
                .code()));

        const auto unknownMain = HID::parseReportDescriptor(
            std::array{
                std::byte{0x05}, std::byte{0x01}, // Usage Page (Generic Desktop)
                std::byte{0x09}, std::byte{0x05}, // Usage (Game Pad)
                std::byte{0xA1}, std::byte{0x01}, // Collection (Application)
                std::byte{0x15}, std::byte{0x00}, // Logical Minimum (0)
                std::byte{0x25}, std::byte{0x01}, // Logical Maximum (1)
                std::byte{0x75}, std::byte{0x01}, // Report Size (1)
                std::byte{0x95}, std::byte{0x01}, // Report Count (1)
                std::byte{0x09}, std::byte{0x30}, // Usage (X)
                std::byte{0xD0},                  // Reserved Main item
                std::byte{0x81}, std::byte{0x02}, // Input (Data, Variable, Absolute)
                std::byte{0xC0},                  // End Collection
            });
        static_cast<void>(
            context.expectTrue("unknown Main item is retained and marks the layout incomplete", unknownMain.ok() && !unknownMain.value().complete));
        if(unknownMain.ok() && !unknownMain.value().fields.empty())
        {
            static_cast<void>(
                context.expectEq("unknown Main item clears prior local usages", std::uint32_t{0}, unknownMain.value().fields[0].usageCount));
        }
    }

    /// ------------------------------------------------------------
    /// Checked report reading and writing
    /// ------------------------------------------------------------

    void testReportCodec(TestSupport::Context &context)
    {
        const auto parsed = HID::parseReportDescriptor(kButtonDescriptor);
        if(!context.expectTrue("codec descriptor parses", parsed.ok()))
        {
            return;
        }

        const HID::Types::Descriptor &descriptor = parsed.value();
        const std::array reportBytes{std::byte{0x01}, std::byte{0x05}};
        const auto view = HID::reportView(descriptor, HID::Types::ReportType::Input, reportBytes);
        if(!context.expectTrue("report ID and payload resolve", view.ok()))
        {
            return;
        }

        const HID::ReportReader reader{descriptor, view.value()};
        static_cast<void>(context.expectTrue("report reader status succeeds", reader.status().ok()));
        static_cast<void>(context.expectEq("first button is pressed", std::uint64_t{1}, reader.readUnsigned(0, 0).value()));
        static_cast<void>(context.expectEq("second button is released", std::uint64_t{0}, reader.readUnsigned(0, 1).value()));
        static_cast<void>(context.expectEq("third button is pressed", std::uint64_t{1}, reader.readUnsigned(0, 2).value()));
        static_cast<void>(context.expectEq(
            "invalid report ID is rejected",
            Status::Code::NotFound,
            HID::reportView(descriptor, HID::Types::ReportType::Input, std::array{std::byte{0x02}, std::byte{0x00}}).status().code()));
        static_cast<void>(context.expectEq(
            "truncated payload is rejected",
            Status::Code::InvalidData,
            HID::reportView(descriptor, HID::Types::ReportType::Input, std::array{std::byte{0x01}}).status().code()));

        std::array<std::byte, 1> payload{};
        HID::ReportWriter writer{descriptor, HID::Types::ReportType::Input, 1, payload};
        static_cast<void>(context.expectTrue("report writer status succeeds", writer.status().ok()));
        static_cast<void>(context.expectTrue("report payload clears", writer.clear().ok()));
        static_cast<void>(context.expectTrue("first button writes", writer.writeUnsigned(0, 1, 0).ok()));
        static_cast<void>(context.expectTrue("third button writes", writer.writeUnsigned(0, 1, 2).ok()));
        static_cast<void>(context.expectEq("writer preserves the exact bit layout", std::byte{0x05}, payload[0]));
        static_cast<void>(
            context.expectEq("out-of-range field value is rejected", Status::Code::InvalidArgument, writer.writeUnsigned(0, 2, 0).code()));
    }

    void testBuilderAndBufferedFields(TestSupport::Context &context)
    {
        const std::array usages{HID::Types::UsageRange{.first = {.page = 0xFF00, .id = 0x01}, .last = {.page = 0xFF00, .id = 0x01}}};
        HID::DescriptorBuilder builder;
        static_cast<void>(context.expectTrue(
            "builder opens vendor application collection",
            builder.beginCollection({.usages = usages, .type = HID::Types::CollectionType::Application}).ok()));

        const HID::FieldDefinition prefix{
            .flags = {.constant = true},
            .logicalMaximum = 255,
            .bitSize = 8,
            .reportCount = 1,
            .reportType = HID::Types::ReportType::Feature,
        };
        static_cast<void>(context.expectTrue("builder adds a prefix byte", builder.addField(prefix).ok()));

        const HID::FieldDefinition field{
            .usages = usages,
            .flags = {.bufferedBytes = true},
            .logicalMaximum = 255,
            .bitSize = 8,
            .reportCount = 4,
            .reportType = HID::Types::ReportType::Feature,
        };
        static_cast<void>(context.expectTrue("builder adds buffered Feature field", builder.addField(field).ok()));
        static_cast<void>(context.expectTrue("builder closes collection", builder.endCollection().ok()));

        auto built = std::move(builder).finish();
        if(!context.expectTrue("builder emits a canonical descriptor", built.ok()))
        {
            return;
        }

        const auto parsed = HID::parseReportDescriptor(built.value());
        if(!context.expectTrue("generated descriptor parses", parsed.ok()))
        {
            return;
        }
        const HID::Types::Descriptor &descriptor = parsed.value();
        const HID::Types::ReportLayout *layout = HID::findReport(descriptor, HID::Types::ReportType::Feature, 0);
        static_cast<void>(context.expectTrue("generated Feature report is discoverable", layout != nullptr));
        if(layout == nullptr)
        {
            return;
        }

        std::array<std::byte, 5> payload{};
        HID::ReportWriter writer{descriptor, HID::Types::ReportType::Feature, 0, payload};
        const std::array source{std::byte{0x12}, std::byte{0x34}, std::byte{0x56}, std::byte{0x78}};
        static_cast<void>(context.expectTrue("buffered Feature field writes", writer.writeBytes(1, source).ok()));

        const HID::ReportReader reader{descriptor, {.type = HID::Types::ReportType::Feature, .reportId = 0, .payload = payload}};
        std::array<std::byte, 4> destination{};
        const auto read = reader.readBytes(1, destination);
        static_cast<void>(context.expectTrue("buffered Feature field reads", read.ok()));
        static_cast<void>(context.expectEq("buffered bytes round trip", source, destination));
        static_cast<void>(context.expectEq(
            "short buffered destination is rejected",
            Status::Code::DestinationTooSmall,
            reader.readBytes(1, std::span<std::byte>{destination}.first(3)).status().code()));

        std::array<std::byte, 5> overlappingPayload{std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40}, std::byte{0x50}};
        HID::ReportWriter overlappingWriter{descriptor, HID::Types::ReportType::Feature, 0, overlappingPayload};
        const std::array expected{std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{0x40}};
        static_cast<void>(context.expectTrue(
            "buffered Feature field writes overlapping source safely",
            overlappingWriter.writeBytes(1, std::span<const std::byte>{overlappingPayload}.first(4)).ok()));
        static_cast<void>(context.expectEq(
            "overlapping write preserves source bytes",
            expected,
            std::array{overlappingPayload[1], overlappingPayload[2], overlappingPayload[3], overlappingPayload[4]}));

        const HID::ReportReader overlappingReader{
            descriptor,
            {.type = HID::Types::ReportType::Feature, .reportId = 0, .payload = overlappingPayload}};
        static_cast<void>(context.expectTrue(
            "buffered Feature field reads overlapping destination safely",
            overlappingReader.readBytes(1, std::span<std::byte>{overlappingPayload}.first(4)).ok()));
        const std::array actualRead{overlappingPayload[0], overlappingPayload[1], overlappingPayload[2], overlappingPayload[3]};
        static_cast<void>(context.expectEq("overlapping read preserves field bytes", expected, actualRead));
    }
} // namespace

namespace GameWIP::Test
{
    /// ------------------------------------------------------------
    /// Test runner
    /// ------------------------------------------------------------

    int runHidTests(const HidTestOptions &options)
    {
        const TestSupport::Types::Reporting::Options reportOptions = GameWIP::Test::Internal::RunnerHelpers::makeReportingOptions(options);
        TestSupport::Runner runner(reportOptions);

        runner.runSuite("HID standards and usage names", testStandardsVersion);
        runner.runSuite("HID descriptor parsing", testDescriptorParsing);
        runner.runSuite("HID report codec", testReportCodec);
        runner.runSuite("HID descriptor builder", testBuilderAndBufferedFields);

        const TestSupport::Types::Reporting::Summary result = runner.result();
        runner.summary(std::format("HID checks passed={} failed={} skipped={}", result.passed, result.failed, result.skipped));
        return GameWIP::Test::Internal::RunnerHelpers::finalizeRunner(runner);
    }
} // namespace GameWIP::Test
