/// @file hid_test.cpp
/// @brief Deterministic HID descriptor and report codec tests.

#include "validation/tests/hid/hid_test.h"

#include "hid/builder.h"
#include "hid/descriptor.h"
#include "hid/device.h"
#include "hid/report.h"
#include "hid/usage.h"
#include "hid/version.h"
#ifdef _WIN32
#include "hid/device/platform/win32/internal/field_flags.h"
#include "hid/win32/raw_input_decoder.h"
#endif
#include "test_support/test_support.h"
#include "validation/tests/internal/helpers/runner_helpers.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string_view>
#include <thread>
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

    constexpr std::array kNullStateDescriptor{
        std::byte{0x05}, std::byte{0x01}, // Usage Page (Generic Desktop)
        std::byte{0x09}, std::byte{0x05}, // Usage (Game Pad)
        std::byte{0xA1}, std::byte{0x01}, // Collection (Application)
        std::byte{0x15}, std::byte{0x00}, // Logical Minimum (0)
        std::byte{0x25}, std::byte{0x02}, // Logical Maximum (2)
        std::byte{0x75}, std::byte{0x02}, // Report Size (2)
        std::byte{0x95}, std::byte{0x01}, // Report Count (1)
        std::byte{0x09}, std::byte{0x30}, // Usage (X)
        std::byte{0x81}, std::byte{0x42}, // Input (Data, Variable, Null State)
        std::byte{0x75}, std::byte{0x06}, // Report Size (6)
        std::byte{0x95}, std::byte{0x01}, // Report Count (1)
        std::byte{0x81}, std::byte{0x03}, // Input (Constant, Variable)
        std::byte{0xC0},                  // End Collection
    };

    constexpr std::array kButtonArrayDescriptor{
        std::byte{0x05}, std::byte{0x01}, // Usage Page (Generic Desktop)
        std::byte{0x09}, std::byte{0x05}, // Usage (Game Pad)
        std::byte{0xA1}, std::byte{0x01}, // Collection (Application)
        std::byte{0x05}, std::byte{0x09}, // Usage Page (Button)
        std::byte{0x19}, std::byte{0x01}, // Usage Minimum (Button 1)
        std::byte{0x29}, std::byte{0x05}, // Usage Maximum (Button 5)
        std::byte{0x15}, std::byte{0x00}, // Logical Minimum (0)
        std::byte{0x25}, std::byte{0x05}, // Logical Maximum (5)
        std::byte{0x75}, std::byte{0x03}, // Report Size (3)
        std::byte{0x95}, std::byte{0x02}, // Report Count (2)
        std::byte{0x81}, std::byte{0x00}, // Input (Data, Array, Absolute)
        std::byte{0xC0},                  // End Collection
    };

    constexpr std::array kSurplusVariableUsagesDescriptor{
        std::byte{0x05}, std::byte{0x01}, // Usage Page (Generic Desktop)
        std::byte{0x09}, std::byte{0x05}, // Usage (Game Pad)
        std::byte{0xA1}, std::byte{0x01}, // Collection (Application)
        std::byte{0x15}, std::byte{0x00}, // Logical Minimum (0)
        std::byte{0x25}, std::byte{0xFF}, // Logical Maximum (255)
        std::byte{0x75}, std::byte{0x08}, // Report Size (8)
        std::byte{0x95}, std::byte{0x03}, // Report Count (3)
        std::byte{0x19}, std::byte{0x30}, // Usage Minimum (X)
        std::byte{0x29}, std::byte{0x31}, // Usage Maximum (Y)
        std::byte{0x81}, std::byte{0x02}, // Input (Data, Variable, Absolute)
        std::byte{0xC0},                  // End Collection
    };

    constexpr std::array kSurplusArrayUsagesDescriptor{
        std::byte{0x05}, std::byte{0x01}, // Usage Page (Generic Desktop)
        std::byte{0x09}, std::byte{0x05}, // Usage (Game Pad)
        std::byte{0xA1}, std::byte{0x01}, // Collection (Application)
        std::byte{0x15}, std::byte{0x00}, // Logical Minimum (0)
        std::byte{0x25}, std::byte{0xFF}, // Logical Maximum (255)
        std::byte{0x75}, std::byte{0x08}, // Report Size (8)
        std::byte{0x95}, std::byte{0x03}, // Report Count (3)
        std::byte{0x19}, std::byte{0x30}, // Usage Minimum (X)
        std::byte{0x29}, std::byte{0x31}, // Usage Maximum (Y)
        std::byte{0x81}, std::byte{0x00}, // Input (Data, Array, Absolute)
        std::byte{0xC0},                  // End Collection
    };

    /// ------------------------------------------------------------
    /// Standards and descriptor parsing
    /// ------------------------------------------------------------

    void testFieldFlagConversion(TestSupport::Context &context)
    {
        using Flags = HID::Types::FieldFlags;
        constexpr std::array members{
            &Flags::constant,
            &Flags::variable,
            &Flags::relative,
            &Flags::wrap,
            &Flags::nonLinear,
            &Flags::noPreferredState,
            &Flags::nullState,
            &Flags::volatileValue,
            &Flags::bufferedBytes,
        };

        // Check each field independently, then every defined flag combination.
        for(std::size_t index = 0; index < members.size(); ++index)
        {
            const std::uint32_t bit = std::uint32_t{1} << index;
            const Flags flags = HID::decodeFieldFlags(bit);
            for(std::size_t field = 0; field < members.size(); ++field)
            {
                if(!context.expectEq("flag bit selects its field", field == index, flags.*members[field]))
                {
                    return;
                }
            }
        }
        for(std::uint32_t bits = 0; bits <= 0x1FFU; ++bits)
        {
            if(!context.expectEq(
                   "defined flags round trip without reserved bits",
                   bits,
                   HID::encodeFieldFlags(HID::decodeFieldFlags(bits | 0x80000000U))))
            {
                return;
            }
        }

#ifdef _WIN32
        // Native button and value capabilities override different decoded bits.
        namespace NativeFlags = HID::Platform::Win32::Internal;
        static_cast<void>(context.expectEq(
            "native button capabilities never mark buffered bytes",
            0x0FFU,
            HID::encodeFieldFlags(NativeFlags::buttonFieldFlags(0x1FFU))));
        static_cast<void>(context.expectEq(
            "native value HasNull clears the raw null bit",
            0x1BFU,
            HID::encodeFieldFlags(NativeFlags::valueFieldFlags(0x1FFU, false))));
        static_cast<void>(context.expectEq(
            "native value HasNull sets a missing raw null bit",
            0x040U,
            HID::encodeFieldFlags(NativeFlags::valueFieldFlags(0, true))));
#endif
    }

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

    void testDeviceMonitor(TestSupport::Context &context)
    {
        HID::DeviceMonitor monitor{};
        const auto opened = monitor.open();
        if(!context.expectTrue("HID device monitor opens", opened.ok()))
        {
            return;
        }

        std::vector<HID::Types::DeviceInfo> devices{};
        bool receivedSnapshot = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
        while(std::chrono::steady_clock::now() < deadline)
        {
            const auto update = monitor.poll(devices);
            if(!context.expectTrue("HID monitor polling succeeds", update.ok()))
            {
                monitor.close();
                return;
            }
            if(update.value())
            {
                receivedSnapshot = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds{5});
        }

        static_cast<void>(context.expectTrue("HID monitor publishes its initial snapshot", receivedSnapshot));
        static_cast<void>(context.expectTrue("HID monitor remains open after publishing", monitor.isOpen()));
        monitor.close();
        static_cast<void>(context.expectFalse("HID monitor closes", monitor.isOpen()));
        static_cast<void>(context.expectEq("closed HID monitor rejects polling", Status::Code::NotOpen, monitor.poll(devices).status().code()));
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

    void testUsageResolution(TestSupport::Context &context)
    {
        const auto variable = HID::parseReportDescriptor(kSurplusVariableUsagesDescriptor);
        if(!context.expectTrue("variable field with fewer usages than values parses", variable.ok()))
        {
            return;
        }

        const HID::Types::Field &variableField = variable.value().fields.front();
        const auto firstUsage = HID::usageAt(variable.value(), variableField, 0);
        const auto secondUsage = HID::usageAt(variable.value(), variableField, 1);
        const auto surplusUsage = HID::usageAt(variable.value(), variableField, 2);
        static_cast<void>(
            context.expectTrue("first variable value resolves to X", firstUsage.has_value() && *firstUsage == HID::Types::Usage{0x01, 0x30}));
        static_cast<void>(
            context.expectTrue("second variable value resolves to Y", secondUsage.has_value() && *secondUsage == HID::Types::Usage{0x01, 0x31}));
        static_cast<void>(context.expectTrue(
            "surplus variable value repeats final usage Y",
            surplusUsage.has_value() && *surplusUsage == HID::Types::Usage{0x01, 0x31}));
        static_cast<void>(
            context.expectFalse("value index past report count has no usage", HID::usageAt(variable.value(), variableField, 3).has_value()));

        const auto array = HID::parseReportDescriptor(kSurplusArrayUsagesDescriptor);
        if(!context.expectTrue("array field with fewer usages than values parses", array.ok()))
        {
            return;
        }

        const HID::Types::Field &arrayField = array.value().fields.front();
        static_cast<void>(
            context.expectFalse("array selector index does not resolve to a usage", HID::usageAt(array.value(), arrayField, 0).has_value()));
        static_cast<void>(
            context.expectFalse("surplus array selector index does not resolve to a usage", HID::usageAt(array.value(), arrayField, 2).has_value()));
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

        std::array<HID::Types::DecodedInputValue, 3> decoded{};
        const auto maximumValues = HID::maximumDecodedInputValues(descriptor);
        static_cast<void>(context.expectTrue("maximum decoded input capacity is available", maximumValues.ok()));
        if(maximumValues.ok())
        {
            static_cast<void>(context.expectEq("padding is excluded from decoded input capacity", std::size_t{3}, maximumValues.value()));
        }
        const auto decodedValues = HID::decodeInputReport(descriptor, reportBytes, decoded);
        static_cast<void>(context.expectTrue("generic input report decoding succeeds", decodedValues.ok()));
        if(decodedValues.ok())
        {
            static_cast<void>(context.expectEq("three button values are decoded", std::size_t{3}, decodedValues.value()));
            static_cast<void>(context.expectEq("decoded values retain their field index", std::uint32_t{0}, decoded[0].fieldIndex));
            static_cast<void>(context.expectEq("decoded values retain their component index", std::uint32_t{2}, decoded[2].valueIndex));
            static_cast<void>(context.expectEq("one-bit controls use the boolean kind", HID::Types::InputValueKind::Boolean, decoded[0].kind));
            static_cast<void>(context.expectEq("decoded button state matches the report", std::uint64_t{1}, decoded[0].rawValue));
            static_cast<void>(context.expectEq("decoded released button remains visible", std::uint64_t{0}, decoded[1].rawValue));
        }
        static_cast<void>(context.expectEq(
            "generic decoder rejects undersized output storage",
            Status::Code::DestinationTooSmall,
            HID::decodeInputReport(descriptor, reportBytes, std::span<HID::Types::DecodedInputValue>{decoded}.first(2)).status().code()));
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
            context.expectEq("out-of-range field value is rejected", Status::Code::InvalidArgument, writer.writeUnsigned(0, 2, 0).status().code()));

        // Reader and writer reject invalid layout relationships without changing the report.
        HID::Types::Descriptor invalidDescriptor = descriptor;
        HID::ReportReader invalidReader{invalidDescriptor, view.value()};
        HID::ReportWriter invalidWriter{invalidDescriptor, HID::Types::ReportType::Input, 1, payload};
        invalidDescriptor.fields[0].reportIndex = static_cast<std::uint32_t>(invalidDescriptor.reports.size());
        static_cast<void>(context.expectEq(
            "reader rejects a field assigned to a missing report",
            Status::Code::InvalidArgument,
            invalidReader.readUnsigned(0).status().code()));
        static_cast<void>(context.expectEq(
            "writer rejects a field assigned to a missing report",
            Status::Code::InvalidArgument,
            invalidWriter.writeUnsigned(0, 1).status().code()));
        static_cast<void>(context.expectEq("invalid field does not change the report", std::byte{0x05}, payload[0]));

        // Native layouts may identify a field without exposing its bit position.
        invalidDescriptor.fields[0] = descriptor.fields[0];
        invalidDescriptor.fields[0].bitOffsetKnown = false;
        static_cast<void>(
            context.expectEq("reader reports an unavailable bit offset", Status::Code::Unsupported, invalidReader.readUnsigned(0).status().code()));
        static_cast<void>(context.expectEq(
            "writer reports an unavailable bit offset",
            Status::Code::Unsupported,
            invalidWriter.writeUnsigned(0, 1).status().code()));
    }

    void testByteAlignedCodec(TestSupport::Context &context)
    {
        constexpr std::array descriptorBytes{
            std::byte{0x05}, std::byte{0x01},                  // Usage Page (Generic Desktop)
            std::byte{0x09}, std::byte{0x05},                  // Usage (Game Pad)
            std::byte{0xA1}, std::byte{0x01},                  // Collection (Application)
            std::byte{0x15}, std::byte{0x00},                  // Logical Minimum (0)
            std::byte{0x26}, std::byte{0xFF}, std::byte{0xFF}, // Logical Maximum (65535)
            std::byte{0x75}, std::byte{0x10},                  // Report Size (16)
            std::byte{0x95}, std::byte{0x01},                  // Report Count (1)
            std::byte{0x09}, std::byte{0x30},                  // Usage (X)
            std::byte{0x81}, std::byte{0x02},                  // Input (Data, Variable, Absolute)
            std::byte{0xC0},                                   // End Collection
        };
        const auto parsed = HID::parseReportDescriptor(descriptorBytes);
        if(!context.expectTrue("byte-aligned descriptor parses", parsed.ok()))
        {
            return;
        }

        std::array payload{std::byte{0x34}, std::byte{0x12}};
        HID::ReportReader reader{parsed.value(), {.type = HID::Types::ReportType::Input, .reportId = 0, .payload = payload}};
        const auto initialValue = reader.readUnsigned(0, 0);
        static_cast<void>(context.expectTrue("byte-aligned 16-bit read succeeds", initialValue.ok()));
        if(initialValue.ok())
        {
            static_cast<void>(context.expectEq("byte-aligned read is little-endian", std::uint64_t{0x1234}, initialValue.value()));
        }

        HID::ReportWriter writer{parsed.value(), HID::Types::ReportType::Input, 0, payload};
        static_cast<void>(context.expectTrue("byte-aligned 16-bit write succeeds", writer.writeUnsigned(0, 0xABCD, 0).ok()));
        static_cast<void>(context.expectEq("byte-aligned write is little-endian", std::array{std::byte{0xCD}, std::byte{0xAB}}, payload));
    }

    void testClosedConnectionFeatureWrite(TestSupport::Context &context)
    {
        HID::DeviceConnection connection{};
        const std::array report{std::byte{0x01}, std::byte{0x02}};
        static_cast<void>(
            context.expectEq("closed HID connection rejects Output writes", Status::Code::NotOpen, connection.writeOutput(report).status().code()));
        static_cast<void>(context.expectEq(
            "closed HID connection rejects Feature writes",
            Status::Code::NotOpen,
            connection.requestFeatureReportWrite(report).status().code()));
        static_cast<void>(
            context.expectEq("closed HID connection rejects Feature polls", Status::Code::NotOpen, connection.pollFeatureReport({}).status().code()));
    }

#ifdef _WIN32
    void testClosedRawInputDecoder(TestSupport::Context &context)
    {
        HID::Win32::RawInputDecoder decoder;
        static_cast<void>(context.expectFalse("new Raw Input decoder is closed", decoder.isOpen()));
        static_cast<void>(context.expectTrue("closed Raw Input decoder has no descriptor", decoder.descriptor() == nullptr));
        static_cast<void>(context.expectEq(
            "closed Raw Input decoder rejects capacity query",
            Status::Code::NotOpen,
            decoder.maximumDecodedInputValues().status().code()));
        static_cast<void>(
            context.expectEq("closed Raw Input decoder rejects reports", Status::Code::NotOpen, decoder.decodeInputReport({}, {}).status().code()));
        static_cast<void>(
            context.expectEq("Raw Input decoder rejects an empty path", Status::Code::InvalidArgument, decoder.open({}).status().code()));
        static_cast<void>(context.expectEq(
            "Raw Input decoder rejects malformed UTF-8 paths",
            Status::Code::InvalidArgument,
            decoder.open(HID::Types::DeviceInfo{.path = std::string{"\xf0\x9f", 2}}).status().code()));
        static_cast<void>(context.expectEq(
            "Raw Input decoder rejects embedded NUL paths",
            Status::Code::InvalidArgument,
            decoder.open(HID::Types::DeviceInfo{.path = std::string{"x\0y", 3}}).status().code()));
        decoder.close();
        static_cast<void>(context.expectFalse("Raw Input decoder remains closed", decoder.isOpen()));
    }
#endif

    void testNullStateDecoding(TestSupport::Context &context)
    {
        const auto parsed = HID::parseReportDescriptor(kNullStateDescriptor);
        if(!context.expectTrue("Null State descriptor parses", parsed.ok()))
        {
            return;
        }

        const std::array reportBytes{std::byte{0x03}};
        std::array<HID::Types::DecodedInputValue, 1> decoded{};
        const auto result = HID::decodeInputReport(parsed.value(), reportBytes, decoded);
        if(!context.expectTrue("Null State Input report decodes", result.ok()))
        {
            return;
        }

        static_cast<void>(context.expectEq("one scalar value is decoded", std::size_t{1}, result.value()));
        static_cast<void>(context.expectEq("out-of-range Null State value is retained", std::uint64_t{3}, decoded[0].rawValue));
        static_cast<void>(context.expectEq("out-of-range value is marked unavailable", HID::Types::InputValueKind::Null, decoded[0].kind));
    }

    void testBufferedInputHasNoScalarValues(TestSupport::Context &context)
    {
        const std::array usages{HID::Types::UsageRange{.first = {.page = 0xFF00, .id = 0x01}, .last = {.page = 0xFF00, .id = 0x01}}};
        HID::DescriptorBuilder builder;
        static_cast<void>(context.expectTrue(
            "builder opens vendor application collection",
            builder.beginCollection({.usages = usages, .type = HID::Types::CollectionType::Application}).ok()));

        const HID::FieldDefinition field{
            .usages = usages,
            .flags = {.bufferedBytes = true},
            .logicalMaximum = 255,
            .bitSize = 8,
            .reportCount = 4,
            .reportType = HID::Types::ReportType::Input,
        };
        static_cast<void>(context.expectTrue("builder adds buffered Input field", builder.addField(field).ok()));
        static_cast<void>(context.expectTrue("builder closes vendor collection", builder.endCollection().ok()));

        auto built = std::move(builder).finish();
        if(!context.expectTrue("builder emits buffered Input layout", built.ok()))
        {
            return;
        }

        const auto parsed = HID::parseReportDescriptor(built.value());
        if(!context.expectTrue("buffered Input descriptor parses", parsed.ok()))
        {
            return;
        }

        const auto maximumValues = HID::maximumDecodedInputValues(parsed.value());
        static_cast<void>(context.expectTrue("buffered Input scalar capacity is available", maximumValues.ok()));
        if(maximumValues.ok())
        {
            static_cast<void>(context.expectEq("buffered Input fields need no scalar slots", std::size_t{0}, maximumValues.value()));
        }

        const std::array reportBytes{std::byte{0x11}, std::byte{0x22}, std::byte{0x33}, std::byte{0x44}};
        const auto decoded = HID::decodeInputReport(parsed.value(), reportBytes, std::span<HID::Types::DecodedInputValue>{});
        static_cast<void>(context.expectTrue("buffered Input report decodes without scalar storage", decoded.ok()));
        if(decoded.ok())
        {
            static_cast<void>(context.expectEq("buffered Input report produces no scalar values", std::size_t{0}, decoded.value()));
        }
    }

    void testButtonArrayDecoding(TestSupport::Context &context)
    {
        const auto parsed = HID::parseReportDescriptor(kButtonArrayDescriptor);
        if(!context.expectTrue("Button Array descriptor parses", parsed.ok()))
        {
            return;
        }

        const HID::Types::Field &field = parsed.value().fields.front();
        static_cast<void>(context.expectTrue("Button Array metadata retains its usage page", field.button));
        static_cast<void>(context.expectTrue("Button Array metadata retains selector semantics", !field.flags.variable));
        static_cast<void>(context.expectEq(
            "Button Array fields use numeric Input values",
            HID::Types::InputValueKind::UnsignedInteger,
            HID::decodedInputKind(field)));

        std::array<HID::Types::DecodedInputValue, 2> decoded{};
        const auto result = HID::decodeInputReport(parsed.value(), std::array{std::byte{0x23}}, decoded);
        if(!context.expectTrue("Button Array selectors decode", result.ok()))
        {
            return;
        }

        static_cast<void>(context.expectEq("two selectors are decoded", std::size_t{2}, result.value()));
        static_cast<void>(context.expectEq("first selector preserves its usage value", std::uint64_t{3}, decoded[0].rawValue));
        static_cast<void>(context.expectEq("second selector preserves its usage value", std::uint64_t{4}, decoded[1].rawValue));
        static_cast<void>(context.expectEq("Button Array selector remains numeric", HID::Types::InputValueKind::UnsignedInteger, decoded[0].kind));
        static_cast<void>(context.expectEq("Button Array selector remains numeric", HID::Types::InputValueKind::UnsignedInteger, decoded[1].kind));

        HID::Types::Descriptor nativeCapabilities = parsed.value();
        nativeCapabilities.source = HID::Types::DescriptorSource::NativeCapabilities;
        const HID::Types::Field &nativeButtonField = nativeCapabilities.fields.front();
        static_cast<void>(context.expectTrue("native Button Array retains its source flags", !nativeButtonField.flags.variable));
        static_cast<void>(context.expectTrue(
            "native button values resolve to individual usages",
            HID::decodedInputUsesPerUsageValues(nativeCapabilities, nativeButtonField)));
        static_cast<void>(context.expectEq(
            "native button values are Boolean states",
            HID::Types::InputValueKind::Boolean,
            HID::decodedInputKind(nativeCapabilities, nativeButtonField)));
        static_cast<void>(context.expectTrue(
            "report-descriptor array selectors do not resolve per usage",
            !HID::decodedInputUsesPerUsageValues(parsed.value(), field)));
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
        if(!context.expectTrue("generated descriptor retains both fields", descriptor.fields.size() == 2))
        {
            return;
        }
        static_cast<void>(context.expectEq("builder and parser retain constant flags", 0x001U, descriptor.fields[0].rawFlags));
        static_cast<void>(context.expectEq("builder and parser retain buffered flags", 0x100U, descriptor.fields[1].rawFlags));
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
        runner.runSuite("HID Main-item flag conversion", testFieldFlagConversion);
        runner.runSuite("HID asynchronous device monitor", testDeviceMonitor);
        runner.runSuite("HID descriptor parsing", testDescriptorParsing);
        runner.runSuite("HID usage resolution", testUsageResolution);
        runner.runSuite("HID report codec", testReportCodec);
        runner.runSuite("HID byte-aligned report codec", testByteAlignedCodec);
        runner.runSuite("HID closed connection Feature writes", testClosedConnectionFeatureWrite);
#ifdef _WIN32
        runner.runSuite("HID closed Raw Input decoder", testClosedRawInputDecoder);
#endif
        runner.runSuite("HID Null State decoding", testNullStateDecoding);
        runner.runSuite("HID buffered Input without scalar values", testBufferedInputHasNoScalarValues);
        runner.runSuite("HID Button Array decoding", testButtonArrayDecoding);
        runner.runSuite("HID descriptor builder", testBuilderAndBufferedFields);

        const TestSupport::Types::Reporting::Summary result = runner.result();
        runner.summary(std::format("HID checks passed={} failed={} skipped={}", result.passed, result.failed, result.skipped));
        return GameWIP::Test::Internal::RunnerHelpers::finalizeRunner(runner);
    }
} // namespace GameWIP::Test
