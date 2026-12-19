/// @file provider.cpp
/// @brief Captures HID interfaces independently of window attachment.

#include "base/thread_name.h"

#include "input/internal/backend_writer.h"
#include "input/backends/hid/win32/backend_policy.h"
#include "input/internal/provider_registry.h"
#include "input/internal/system_state.h"
#include "input/internal/value.h"
#include "input/backends/hid/win32/internal/provider.h"
#include "input/platform/win32/internal/device_metadata.h"
#include "input/platform/win32/internal/keyboard_mapping.h"
#include "input/platform/win32/internal/unicode.h"

#include "hid/descriptor.h"
#include "hid/report.h"
#include "hid/usage.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace GameWIP::Input::Platform::Win32
{
    namespace
    {
        using HidDescriptor = GameWIP::HID::Types::Descriptor;
        using HidField = GameWIP::HID::Types::Field;
        using HidReport = GameWIP::HID::Types::ReportLayout;
        using HidUsage = GameWIP::HID::Types::Usage;
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;

        // ------------------------------------------------------------
        // Device identity and diagnostic context
        // ------------------------------------------------------------

        [[nodiscard]] std::string queryLogicalPersistentKey(std::string_view path) noexcept
        {
            try
            {
                return containerPersistentKey(utf8ToWide(path));
            }
            catch(...)
            {
                return {};
            }
        }

        [[nodiscard]] Status withDiagnosticContext(const Status &status, std::string_view context) noexcept
        {
            const GameWIP::Status::Types::Diagnostic *diagnostic = status.diagnostic();
            try
            {
                std::string message{context};
                if(diagnostic != nullptr && !diagnostic->message.empty())
                {
                    message.append("; ");
                    message.append(diagnostic->message);
                }

                if(diagnostic != nullptr && diagnostic->nativeCode.has_value())
                {
                    return Status::withDiagnostic(status.code(), *diagnostic->nativeCode, message);
                }
                return Status::withDiagnostic(status.code(), message);
            }
            catch(...)
            {
                return status;
            }
        }

        [[nodiscard]] Status withInterfacePath(const Status &status, std::string_view path) noexcept
        {
            const GameWIP::Status::Types::Diagnostic *diagnostic = status.diagnostic();
            try
            {
                std::string message{"interface_path="};
                message.append(path);
                if(diagnostic != nullptr && !diagnostic->message.empty())
                {
                    message.append("; ");
                    message.append(diagnostic->message);
                }

                if(diagnostic != nullptr && diagnostic->nativeCode.has_value())
                {
                    return Status::withDiagnostic(status.code(), *diagnostic->nativeCode, message);
                }
                return Status::withDiagnostic(status.code(), message);
            }
            catch(...)
            {
                return status;
            }
        }

        // ------------------------------------------------------------
        // Descriptor fingerprinting
        // ------------------------------------------------------------

        struct DescriptorFingerprint
        {
            std::uint64_t first = 14695981039346656037ULL;
            std::uint64_t second = 0x9E3779B97F4A7C15ULL;

            void addByte(std::uint8_t value) noexcept
            {
                first = (first ^ value) * 1099511628211ULL;
                second ^= static_cast<std::uint64_t>(value) + 0x9E3779B97F4A7C15ULL + (second << 6U) + (second >> 2U);
            }

            template <typename T>
            void add(T value) noexcept
                requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
            {
                using Unsigned = std::make_unsigned_t<T>;
                const Unsigned encoded = static_cast<Unsigned>(value);
                for(std::size_t index = 0; index < sizeof(Unsigned); ++index)
                {
                    addByte(static_cast<std::uint8_t>(encoded >> (index * 8U)));
                }
            }

            void add(bool value) noexcept
            {
                addByte(value ? 1U : 0U);
            }

            template <typename T>
            void addEnum(T value) noexcept
                requires(std::is_enum_v<T>)
            {
                add(static_cast<std::underlying_type_t<T>>(value));
            }
        };

        [[nodiscard]] std::array<std::uint64_t, 2> descriptorFingerprint(const HidDescriptor &descriptor) noexcept
        {
            DescriptorFingerprint fingerprint{};
            fingerprint.addEnum(descriptor.source);
            fingerprint.add(descriptor.usesReportIds);
            fingerprint.add(descriptor.complete);

            fingerprint.add(static_cast<std::uint64_t>(descriptor.collections.size()));
            for(const auto &collection : descriptor.collections)
            {
                fingerprint.add(collection.parent);
                fingerprint.add(collection.usageOffset);
                fingerprint.add(collection.usageCount);
                fingerprint.add(collection.stringOffset);
                fingerprint.add(collection.stringCount);
                fingerprint.add(collection.designatorOffset);
                fingerprint.add(collection.designatorCount);
                fingerprint.add(collection.usage.page);
                fingerprint.add(collection.usage.id);
                fingerprint.addEnum(collection.type);
            }

            fingerprint.add(static_cast<std::uint64_t>(descriptor.fields.size()));
            for(const HidField &field : descriptor.fields)
            {
                fingerprint.add(field.reportIndex);
                fingerprint.add(field.collection);
                fingerprint.add(field.usageOffset);
                fingerprint.add(field.usageCount);
                fingerprint.add(field.stringOffset);
                fingerprint.add(field.stringCount);
                fingerprint.add(field.designatorOffset);
                fingerprint.add(field.designatorCount);
                fingerprint.add(field.bitOffset);
                fingerprint.add(field.bitOffsetKnown);
                fingerprint.add(field.bitSize);
                fingerprint.add(field.reportCount);
                fingerprint.add(field.logicalMinimum);
                fingerprint.add(field.logicalMaximum);
                fingerprint.add(field.physicalMinimum);
                fingerprint.add(field.physicalMaximum);
                fingerprint.add(field.unitExponent);
                fingerprint.add(field.unit);
                fingerprint.add(field.reportId);
                fingerprint.addEnum(field.reportType);
                fingerprint.add(field.button);
                fingerprint.add(field.flags.constant);
                fingerprint.add(field.flags.variable);
                fingerprint.add(field.flags.relative);
                fingerprint.add(field.flags.wrap);
                fingerprint.add(field.flags.nonLinear);
                fingerprint.add(field.flags.noPreferredState);
                fingerprint.add(field.flags.nullState);
                fingerprint.add(field.flags.volatileValue);
                fingerprint.add(field.flags.bufferedBytes);
                fingerprint.add(field.rawFlags);
            }

            fingerprint.add(static_cast<std::uint64_t>(descriptor.reports.size()));
            for(const HidReport &report : descriptor.reports)
            {
                fingerprint.add(report.fieldIndexOffset);
                fingerprint.add(report.fieldCount);
                fingerprint.add(report.bitLength);
                fingerprint.add(report.reportId);
                fingerprint.addEnum(report.type);
                fingerprint.add(report.bitLengthKnown);
            }

            fingerprint.add(static_cast<std::uint64_t>(descriptor.reportFieldIndices.size()));
            for(const std::uint32_t fieldIndex : descriptor.reportFieldIndices)
            {
                fingerprint.add(fieldIndex);
            }

            fingerprint.add(static_cast<std::uint64_t>(descriptor.usageRanges.size()));
            for(const auto &range : descriptor.usageRanges)
            {
                fingerprint.add(range.first.page);
                fingerprint.add(range.first.id);
                fingerprint.add(range.last.page);
                fingerprint.add(range.last.id);
                fingerprint.add(range.delimiterSet);
            }

            const auto addLocalRanges = [&fingerprint](const auto &ranges)
            {
                fingerprint.add(static_cast<std::uint64_t>(ranges.size()));
                for(const auto &range : ranges)
                {
                    fingerprint.add(range.first);
                    fingerprint.add(range.last);
                    fingerprint.add(range.delimiterSet);
                }
            };
            addLocalRanges(descriptor.stringRanges);
            addLocalRanges(descriptor.designatorRanges);

            fingerprint.add(static_cast<std::uint64_t>(descriptor.opaqueItems.size()));
            for(const auto &item : descriptor.opaqueItems)
            {
                fingerprint.add(item.byteOffset);
                fingerprint.add(item.byteOffsetInData);
                fingerprint.add(item.byteCount);
                fingerprint.add(item.type);
                fingerprint.add(item.tag);
                fingerprint.add(item.longItem);
            }
            fingerprint.add(static_cast<std::uint64_t>(descriptor.opaqueData.size()));
            for(const std::byte value : descriptor.opaqueData)
            {
                fingerprint.addByte(std::to_integer<std::uint8_t>(value));
            }

            return {fingerprint.first, fingerprint.second};
        }

        // ------------------------------------------------------------
        // Map HID descriptors to Input metadata
        // ------------------------------------------------------------

        // Bound frame work while allowing report bursts across multiple devices.
        constexpr std::size_t kMaximumReportsPerCapture = 256;
        struct TopLevelUsage
        {
            std::uint16_t page = 0;
            std::uint16_t usage = 0;
        };

        [[nodiscard]] Status failure(Code code) noexcept
        {
            return Status(code);
        }

        void recordDroppedRawInputObservations(
            Internal::BackendWriter &writer,
            std::string_view path,
            std::uint64_t count,
            std::string_view context,
            const Status &cause) noexcept
        {
            if(count == 0)
            {
                return;
            }

            writer.recordDroppedObservations(count);
            writer.recordBackendFailure(Types::BackendKind::Win32Hid, withInterfacePath(cause, path), context);
        }

        [[nodiscard]] TopLevelUsage topLevelUsage(const HidDescriptor &descriptor, const HidField &field) noexcept
        {
            if(field.collection >= descriptor.collections.size())
            {
                return {};
            }

            std::uint32_t collectionIndex = field.collection;
            for(std::size_t depth = 0; depth < descriptor.collections.size(); ++depth)
            {
                const GameWIP::HID::Types::Collection &collection = descriptor.collections[collectionIndex];
                if(collection.parent == UINT32_MAX)
                {
                    return {collection.usage.page, collection.usage.id};
                }
                if(collection.parent >= descriptor.collections.size())
                {
                    return {};
                }
                collectionIndex = collection.parent;
            }
            return {};
        }

        [[nodiscard]] Types::DeviceCategory categoryFor(TopLevelUsage usage) noexcept
        {
            if(usage.page == 0x01)
            {
                switch(usage.usage)
                {
                case 0x01:
                    // The HID Pointer usage identifies a collection, not absolute pointer coordinates.
                    break;
                case 0x02:
                    return Types::DeviceCategory::Mouse;
                case 0x04:
                case 0x05:
                case 0x08:
                    return Types::DeviceCategory::GameController;
                case 0x06:
                case 0x07:
                    return Types::DeviceCategory::Keyboard;
                default:
                    break;
                }
            }
            else if(usage.page == 0x0D)
            {
                switch(usage.usage)
                {
                case 0x02:
                case 0x03:
                    return Types::DeviceCategory::Pen;
                case 0x04:
                case 0x05:
                    return Types::DeviceCategory::TouchSurface;
                default:
                    break;
                }
            }
            else if(usage.page == 0x20)
            {
                return Types::DeviceCategory::Sensor;
            }
            return Types::DeviceCategory::None;
        }

        [[nodiscard]] std::optional<Types::StandardId> standardFor(HidUsage usage, TopLevelUsage topLevel, bool variable) noexcept
        {
            if(!variable)
            {
                return std::nullopt;
            }

            if(usage.page == 0x07 && isStandardKeyboardUsage(usage.id))
            {
                return Types::StandardId{Types::StandardDomain::Keyboard, usage.id};
            }

            if(topLevel.page == 0x01 && topLevel.usage == 0x02 && usage.page == 0x09)
            {
                constexpr std::array<Types::StandardId, 16> mouseButtons{{
                    Standard::Mouse::Left,
                    Standard::Mouse::Right,
                    Standard::Mouse::Middle,
                    Standard::Mouse::X1,
                    Standard::Mouse::X2,
                    Standard::Mouse::Button6,
                    Standard::Mouse::Button7,
                    Standard::Mouse::Button8,
                    Standard::Mouse::Button9,
                    Standard::Mouse::Button10,
                    Standard::Mouse::Button11,
                    Standard::Mouse::Button12,
                    Standard::Mouse::Button13,
                    Standard::Mouse::Button14,
                    Standard::Mouse::Button15,
                    Standard::Mouse::Button16,
                }};
                if(usage.id >= 1 && usage.id <= mouseButtons.size())
                {
                    return mouseButtons[usage.id - 1U];
                }
            }

            if(topLevel.page == 0x01 && topLevel.usage == 0x04 && usage.page == 0x09)
            {
                constexpr std::array<Types::StandardId, 11> gamepadButtons{{
                    Standard::Gamepad::South,
                    Standard::Gamepad::East,
                    Standard::Gamepad::West,
                    Standard::Gamepad::North,
                    Standard::Gamepad::LeftShoulder,
                    Standard::Gamepad::RightShoulder,
                    Standard::Gamepad::Back,
                    Standard::Gamepad::Start,
                    Standard::Gamepad::LeftStickButton,
                    Standard::Gamepad::RightStickButton,
                    Standard::Gamepad::Guide,
                }};
                if(usage.id >= 1 && usage.id <= gamepadButtons.size())
                {
                    return gamepadButtons[usage.id - 1U];
                }
            }

            return std::nullopt;
        }

        [[nodiscard]] Types::ControlCategory controlCategoriesFor(
            HidUsage usage,
            const HidField &field,
            Types::ValueKind kind,
            std::optional<Types::StandardId> standard) noexcept
        {
            using Category = Types::ControlCategory;
            if(standard.has_value())
            {
                switch(standard->domain)
                {
                case Types::StandardDomain::Keyboard:
                    return Category::Key;
                case Types::StandardDomain::Mouse:
                    switch(standard->code)
                    {
                    case 0x06:
                        return Category::Axis;
                    case 0x07:
                        return Category::Wheel;
                    default:
                        return Category::Button;
                    }
                case Types::StandardDomain::Gamepad:
                    switch(standard->code)
                    {
                    case 0x10:
                    case 0x11:
                    case 0x12:
                    case 0x13:
                        return Category::Axis;
                    default:
                        return Category::Button;
                    }
                case Types::StandardDomain::Pointer:
                    return Category::Pointer;
                case Types::StandardDomain::Sensor:
                    return Category::Sensor;
                case Types::StandardDomain::Generic:
                case Types::StandardDomain::None:
                    break;
                }
            }

            switch(usage.page)
            {
            case 0x07:
                return Category::Key;
            case 0x09:
                return Category::Button;
            case 0x0D:
                return kind == Types::ValueKind::Boolean ? Category::Touch | Category::Button : Category::Touch;
            case 0x20:
                return Category::Sensor;
            case 0x01:
                switch(usage.id)
                {
                case 0x30:
                case 0x31:
                case 0x32:
                case 0x33:
                case 0x34:
                case 0x35:
                    return Category::Axis;
                case 0x36:
                    return Category::Slider;
                case 0x37:
                    return Category::Dial;
                case 0x38:
                    return Category::Wheel;
                case 0x39:
                    return Category::Hat;
                default:
                    break;
                }
                break;
            default:
                break;
            }

            if(kind == Types::ValueKind::Boolean)
            {
                return Category::Button;
            }

            if(field.flags.relative || (field.flags.variable && field.unit == 0 && field.logicalMaximum > field.logicalMinimum))
            {
                return Category::Axis;
            }
            return Category::None;
        }

        [[nodiscard]] Types::NumericStorage storageFor(bool signedValue, std::uint32_t bitSize) noexcept
        {
            if(bitSize <= 8)
            {
                return signedValue ? Types::NumericStorage::Signed8 : Types::NumericStorage::Unsigned8;
            }
            if(bitSize <= 16)
            {
                return signedValue ? Types::NumericStorage::Signed16 : Types::NumericStorage::Unsigned16;
            }
            if(bitSize <= 32)
            {
                return signedValue ? Types::NumericStorage::Signed32 : Types::NumericStorage::Unsigned32;
            }
            return signedValue ? Types::NumericStorage::Signed64 : Types::NumericStorage::Unsigned64;
        }

        [[nodiscard]] Types::NumericInfo numericFor(const HidField &field, HidUsage usage) noexcept
        {
            const bool signedValue = field.logicalMinimum < 0;
            Types::NumericInfo numeric{
                .nativeStorage = storageFor(signedValue, field.bitSize),
                .unitExponent = field.unitExponent,
                .nullStateSupported = field.flags.nullState,
            };
            numeric.minimum = signedValue ? Types::Scalar{static_cast<std::int64_t>(field.logicalMinimum)}
                                          : Types::Scalar{static_cast<std::uint64_t>(std::max(field.logicalMinimum, 0))};
            numeric.maximum = signedValue ? Types::Scalar{field.logicalMaximum}
                                          : Types::Scalar{static_cast<std::uint64_t>(std::max<std::int64_t>(field.logicalMaximum, 0))};
            const bool hatSwitch = usage.page == 0x01 && usage.id == 0x39;
            if(field.flags.variable && !field.flags.relative && field.unit == 0 && !hatSwitch)
            {
                Internal::declareRangeNormalization(numeric);
            }
            return numeric;
        }

        [[nodiscard]] Types::ValueKind valueKindFor(const HidDescriptor &descriptor, const HidField &field) noexcept
        {
            switch(GameWIP::HID::decodedInputKind(descriptor, field))
            {
            case GameWIP::HID::Types::InputValueKind::Boolean:
                return Types::ValueKind::Boolean;
            case GameWIP::HID::Types::InputValueKind::SignedInteger:
                return Types::ValueKind::SignedInteger;
            case GameWIP::HID::Types::InputValueKind::UnsignedInteger:
            case GameWIP::HID::Types::InputValueKind::Null:
                return Types::ValueKind::UnsignedInteger;
            }
            return Types::ValueKind::None;
        }

        [[nodiscard]] std::string elementName(HidUsage usage, std::uint32_t fieldIndex, std::uint32_t valueIndex, bool repeated)
        {
            std::string name;
            const GameWIP::HID::UsageInfo usageNames = GameWIP::HID::usageInfo(usage);
            if(!usageNames.pageName.empty())
            {
                name.assign(usageNames.pageName);
                name.push_back(' ');
            }
            if(!usageNames.name.empty())
            {
                name.append(usageNames.name);
            }
            else if(usage.isValid())
            {
                name += "Usage " + std::to_string(usage.page) + ":" + std::to_string(usage.id);
            }
            else
            {
                name += "Field " + std::to_string(fieldIndex);
            }
            if(repeated)
            {
                name += " [" + std::to_string(valueIndex) + "]";
            }
            return name;
        }

        [[nodiscard]] Types::DeviceCategory categoriesForDevice(const HidDescriptor &descriptor) noexcept
        {
            Types::DeviceCategory categories = Types::DeviceCategory::None;
            for(const HidField &field : descriptor.fields)
            {
                if(field.reportType != GameWIP::HID::Types::ReportType::Input)
                {
                    continue;
                }

                categories |= categoryFor(topLevelUsage(descriptor, field));
            }

            if(categories == Types::DeviceCategory::None && !descriptor.collections.empty())
            {
                const GameWIP::HID::Types::Collection &collection = descriptor.collections.front();
                categories |= categoryFor({collection.usage.page, collection.usage.id});
            }
            return categories;
        }

        // ------------------------------------------------------------
        // Register parsed devices and their controls
        // ------------------------------------------------------------

        [[nodiscard]] Status registerHidDevice(
            HidProviderState &provider,
            const GameWIP::HID::Types::DeviceInfo &nativeInfo,
            Internal::BackendWriter &writer,
            GameWIP::HID::DeviceConnection *openedConnection,
            GameWIP::HID::Platform::Win32::Internal::RawInputDecoder *openedRawInputDecoder,
            std::string_view logicalPersistentKey) noexcept
        {
            if(nativeInfo.path.empty())
            {
                return failure(Code::InvalidArgument);
            }
            if(provider.devices.size() >= HidProviderState::kMaximumDevices)
            {
                return failure(Code::SizeLimitExceeded);
            }
            if(!nativeInfo.accessible && openedConnection == nullptr && openedRawInputDecoder == nullptr)
            {
                return failure(Code::Unsupported);
            }
            if((openedConnection == nullptr) == (openedRawInputDecoder == nullptr))
            {
                return failure(Code::InvalidArgument);
            }

            try
            {
                HidProviderDevice binding{};
                binding.path = nativeInfo.path;
                binding.sourcePersistentKey = "win32:device:path:" + nativeInfo.path;
                const bool hasContainerIdentity = !logicalPersistentKey.empty();
                std::string logicalKey{logicalPersistentKey};
                if(!hasContainerIdentity)
                {
                    logicalKey = binding.sourcePersistentKey;
                }

                // Retain the completed transport and size reusable report storage.
                if(openedConnection != nullptr)
                {
                    if(!openedConnection->isOpen())
                    {
                        return failure(Code::NotOpen);
                    }
                    binding.connection = std::move(*openedConnection);
                }
                else if(openedRawInputDecoder != nullptr)
                {
                    if(!openedRawInputDecoder->isOpen())
                    {
                        return failure(Code::NotOpen);
                    }
                    binding.rawInputDecoder = std::move(*openedRawInputDecoder);
                    binding.rawInputActive = true;
                }
                const HidDescriptor *descriptor = binding.rawInputActive ? binding.rawInputDecoder.descriptor() : binding.connection.descriptor();
                if(descriptor == nullptr)
                {
                    return failure(Code::InvalidData);
                }
                binding.descriptorFingerprint = descriptorFingerprint(*descriptor);

                const auto maximumValues = GameWIP::HID::maximumDecodedInputValues(*descriptor);
                if(!maximumValues.ok())
                {
                    return maximumValues.status();
                }
                if(maximumValues.value() > HidProviderState::kMaximumElementsPerDevice)
                {
                    return failure(Code::SizeLimitExceeded);
                }

                std::size_t maximumReportBytes = 0;
                for(const HidReport &report : descriptor->reports)
                {
                    if(report.type != GameWIP::HID::Types::ReportType::Input)
                    {
                        continue;
                    }
                    const std::size_t prefixBytes = descriptor->usesReportIds ? 1U : 0U;
                    if(report.byteLength() > HidProviderState::kMaximumReportBytes - prefixBytes)
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    maximumReportBytes = std::max(maximumReportBytes, report.byteLength() + prefixBytes);
                }
                if(maximumReportBytes == 0)
                {
                    return Status::withDiagnostic(Code::Unsupported, "The HID interface has no Input reports.");
                }
                binding.reportBuffer.resize(maximumReportBytes);
                provider.decodedValues.resize(std::max(provider.decodedValues.size(), maximumValues.value()));
                if(writer.capturesParsedHidFields())
                {
                    provider.fieldScratch.reserve(std::max(provider.fieldScratch.capacity(), maximumValues.value()));
                }

                Types::DeviceInfo inputDescriptor{
                    .origin = Types::DeviceOrigin::Physical,
                    .name = nativeInfo.name,
                    .manufacturer = nativeInfo.manufacturer,
                    .persistentKey = logicalKey,
                    .identityConfidence = hasContainerIdentity ? Types::IdentityConfidence::DeviceUnique : Types::IdentityConfidence::ConnectionPath,
                    .vendorId = nativeInfo.vendorId == 0 ? std::nullopt : std::optional<std::uint16_t>{nativeInfo.vendorId},
                    .productId = nativeInfo.productId == 0 ? std::nullopt : std::optional<std::uint16_t>{nativeInfo.productId},
                    .connected = true,
                };
                inputDescriptor.sources.push_back({
                    .backend = Types::BackendKind::Win32Hid,
                    .backendName = "Win32 HID",
                    .active = true,
                    .persistentKey = binding.sourcePersistentKey,
                    .transportLocator = nativeInfo.path,
                    .identityConfidence = Types::IdentityConfidence::ConnectionPath,
                    .vendorId = inputDescriptor.vendorId,
                    .productId = inputDescriptor.productId,
                    .categories = categoriesForDevice(*descriptor),
                });

                // Build one reusable mapping entry for every decoded scalar.
                binding.elements.reserve(maximumValues.value());
                inputDescriptor.elements.reserve(maximumValues.value());
                for(const HidReport &report : descriptor->reports)
                {
                    if(report.type != GameWIP::HID::Types::ReportType::Input)
                    {
                        continue;
                    }
                    if(report.fieldIndexOffset > descriptor->reportFieldIndices.size() ||
                       report.fieldCount > descriptor->reportFieldIndices.size() - report.fieldIndexOffset)
                    {
                        return failure(Code::InvalidData);
                    }

                    HidReportBinding reportBinding{
                        .reportId = report.reportId,
                        .elementOffset = binding.elements.size(),
                    };
                    const std::size_t fieldEnd = static_cast<std::size_t>(report.fieldIndexOffset) + report.fieldCount;
                    for(std::size_t fieldOffset = report.fieldIndexOffset; fieldOffset < fieldEnd; ++fieldOffset)
                    {
                        const std::uint32_t fieldIndex = descriptor->reportFieldIndices[fieldOffset];
                        if(fieldIndex >= descriptor->fields.size())
                        {
                            return failure(Code::InvalidData);
                        }
                        const HidField &field = descriptor->fields[fieldIndex];
                        if(field.flags.constant || field.flags.bufferedBytes)
                        {
                            continue;
                        }
                        if(field.reportCount == 0 || field.reportCount > HidProviderState::kMaximumElementsPerDevice - binding.elements.size())
                        {
                            return failure(Code::SizeLimitExceeded);
                        }

                        const TopLevelUsage topUsage = topLevelUsage(*descriptor, field);
                        const bool perUsageValues = GameWIP::HID::decodedInputUsesPerUsageValues(*descriptor, field);
                        for(std::uint32_t valueIndex = 0; valueIndex < field.reportCount; ++valueIndex)
                        {
                            const HidUsage usage =
                                perUsageValues ? GameWIP::HID::usageAt(*descriptor, field, valueIndex).value_or(HidUsage{}) : HidUsage{};
                            const Types::ValueKind kind = valueKindFor(*descriptor, field);
                            const bool relative = field.flags.relative;
                            const bool numeric = kind != Types::ValueKind::Boolean;
                            const std::optional<Types::StandardId> standard = standardFor(usage, topUsage, perUsageValues);
                            Types::ElementInfo element{
                                .name = elementName(usage, fieldIndex, valueIndex, field.reportCount > 1),
                                .persistentKey =
                                    binding.sourcePersistentKey + ":control:" + std::to_string(fieldIndex) + ":" + std::to_string(valueIndex),
                                .identity =
                                    {
                                        .standard = standard,
                                        .hid = usage.isValid() ? std::optional<Types::HidControlId>{Types::HidControlId{
                                                                     .usagePage = usage.page,
                                                                     .usage = usage.id,
                                                                     .collection = field.collection,
                                                                     .reportId = field.reportId,
                                                                     .component = valueIndex,
                                                                 }}
                                                               : std::nullopt,
                                    },
                                .categories = controlCategoriesFor(usage, field, kind, standard),
                                .kind = kind,
                                .reporting = relative ? Types::ReportingMode::Relative : Types::ReportingMode::Absolute,
                                .authoritativeBackend = Types::BackendKind::Win32Hid,
                                .provenance = Types::ValueProvenance::NativeDecoded,
                            };
                            if(numeric)
                            {
                                element.components.push_back({.index = 0, .name = "Value", .numeric = numericFor(field, usage)});
                            }

                            inputDescriptor.elements.push_back(std::move(element));
                            binding.elements.push_back({
                                .fieldIndex = fieldIndex,
                                .valueIndex = valueIndex,
                                .relative = relative,
                                .valueIsUsageSelector = !perUsageValues,
                            });
                        }
                    }
                    reportBinding.elementCount = binding.elements.size() - reportBinding.elementOffset;
                    binding.reports.push_back(reportBinding);
                }

                // Register the source, then retain its assigned runtime IDs.
                provider.devices.reserve(provider.devices.size() + 1U);
                const auto registered = writer.registerDevice(inputDescriptor);
                if(!registered.ok())
                {
                    return withDiagnosticContext(registered.status(), "Input rejected the parsed HID interface descriptor.");
                }
                binding.inputDevice = registered.value();
                binding.connected = true;
                for(std::size_t index = 0; index < binding.elements.size(); ++index)
                {
                    binding.elements[index].id = inputDescriptor.elements[index].id;
                }
                provider.devices.push_back(std::move(binding));
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return failure(Code::OutOfMemory);
            }
            catch(...)
            {
                return failure(Code::Unknown);
            }
        }

        // ------------------------------------------------------------
        // Open devices asynchronously and buffer early reports
        // ------------------------------------------------------------

        [[nodiscard]] Status startHidOpenWorker(HidProviderState &provider) noexcept
        {
            static_assert(std::is_nothrow_move_constructible_v<HidOpenResult>);
            if(provider.openWorker.joinable())
            {
                return {};
            }

            try
            {
                provider.pendingOpenRequests.reserve(HidProviderState::kMaximumPendingOpenRequests);
                provider.pendingRawInputReports.reserve(HidProviderState::kMaximumPendingRawInputReports);
                provider.openResults.reserve(HidProviderState::kMaximumPendingOpenRequests);
                provider.readyOpenResults.reserve(HidProviderState::kMaximumPendingOpenRequests);
                provider.openWorker = std::jthread(
                    [&provider](const std::stop_token &stopToken)
                    {
                        GameWIP::Base::setCurrentThreadName("Input HID Open");

                        for(;;)
                        {
                            HidOpenRequest request{};
                            {
                                std::unique_lock lock{provider.openMutex};
                                provider.openCondition.wait(
                                    lock,
                                    stopToken,
                                    [&provider]
                                    {
                                        return !provider.openRequests.empty();
                                    });
                                if(stopToken.stop_requested())
                                {
                                    return;
                                }

                                request = std::move(provider.openRequests.front());
                                provider.openRequests.pop_front();
                            }

                            HidOpenResult result{};
                            result.id = request.id;
                            result.kind = request.kind;
                            result.device = std::move(request.device);
                            if(result.kind == HidOpenKind::DeviceConnection)
                            {
                                result.status = result.connection.open(result.device).status();
                            }
                            else
                            {
                                result.status = result.rawInputDecoder.open(result.device).status();
                            }
                            if(result.status.ok())
                            {
                                result.logicalPersistentKey = queryLogicalPersistentKey(result.device.path);
                            }

                            std::lock_guard lock{provider.openMutex};
                            if(stopToken.stop_requested())
                            {
                                return;
                            }
                            provider.openResults.push_back(std::move(result));
                        }
                    });
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return failure(Code::OutOfMemory);
            }
            catch(...)
            {
                return failure(Code::Unknown);
            }
        }

        void captureDeviceReport(
            HidProviderDevice &device,
            HidProviderState &provider,
            Internal::BackendWriter &writer,
            std::span<const std::byte> reportBytes) noexcept;

        [[nodiscard]] Status replaceHidDevice(
            HidProviderState &provider,
            std::vector<HidProviderDevice>::iterator existing,
            const GameWIP::HID::Types::DeviceInfo &nativeInfo,
            GameWIP::HID::DeviceConnection &openedConnection,
            std::string_view logicalPersistentKey,
            Internal::BackendWriter &writer) noexcept;

        void stopHidOpenWorker(HidProviderState &provider) noexcept
        {
            if(provider.openWorker.joinable())
            {
                provider.openWorker.request_stop();
                provider.openCondition.notify_all();
                provider.openWorker.join();
            }

            std::lock_guard lock{provider.openMutex};
            provider.openRequests.clear();
            provider.openResults.clear();
            provider.readyOpenResults.clear();
            provider.pendingOpenRequests.clear();
            provider.pendingRawInputReports.clear();
            provider.pendingRawInputBytes = 0;
            provider.outstandingOpenRequests = 0;
        }

        [[nodiscard]] bool hasPendingHidOpen(const HidProviderState &provider, std::string_view path) noexcept
        {
            return std::find_if(
                       provider.pendingOpenRequests.begin(),
                       provider.pendingOpenRequests.end(),
                       [path](const PendingHidOpen &pending)
                       {
                           return pending.path == path;
                       }) != provider.pendingOpenRequests.end();
        }

        [[nodiscard]] Status queueHidOpen(HidProviderState &provider, const GameWIP::HID::Types::DeviceInfo &device, HidOpenKind kind) noexcept
        {
            if(device.path.empty())
            {
                return failure(Code::InvalidArgument);
            }
            if(hasPendingHidOpen(provider, device.path))
            {
                return {};
            }
            if(provider.pendingOpenRequests.size() >= HidProviderState::kMaximumPendingOpenRequests)
            {
                return failure(Code::SizeLimitExceeded);
            }

            try
            {
                HidOpenRequest request{
                    .kind = kind,
                    .device = device,
                };
                std::unique_lock lock{provider.openMutex};
                if(provider.outstandingOpenRequests >= HidProviderState::kMaximumPendingOpenRequests)
                {
                    return failure(Code::ResourceBusy);
                }

                request.id = provider.nextOpenRequestId++;
                if(provider.nextOpenRequestId == 0)
                {
                    provider.nextOpenRequestId = 1;
                }
                provider.pendingOpenRequests.push_back({
                    .id = request.id,
                    .kind = kind,
                    .path = device.path,
                });
                try
                {
                    provider.openRequests.push_back(std::move(request));
                }
                catch(...)
                {
                    provider.pendingOpenRequests.pop_back();
                    throw;
                }
                ++provider.outstandingOpenRequests;
                lock.unlock();
                provider.openCondition.notify_one();
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return failure(Code::OutOfMemory);
            }
            catch(...)
            {
                return failure(Code::Unknown);
            }
        }

        [[nodiscard]] Status setDeviceConnected(HidProviderDevice &device, bool connected, Internal::BackendWriter &writer) noexcept
        {
            if(device.connected == connected)
            {
                return {};
            }

            const Status status = writer.setSourceConnected(
                device.inputDevice,
                Types::BackendKind::Win32Hid,
                device.sourcePersistentKey,
                connected,
                connected ? Types::EventCause::Resynchronized : Types::EventCause::Disconnected);
            if(status.ok())
            {
                device.connected = connected;
            }
            return status;
        }

        [[nodiscard]] Status reopenHidDevice(
            HidProviderDevice &device,
            Internal::BackendWriter &writer,
            GameWIP::HID::DeviceConnection &connection,
            GameWIP::HID::DeviceConnection &changedDescriptorConnection) noexcept
        {
            if(!connection.isOpen())
            {
                return failure(Code::NotOpen);
            }

            const HidDescriptor *newDescriptor = connection.descriptor();
            if(newDescriptor == nullptr || descriptorFingerprint(*newDescriptor) != device.descriptorFingerprint)
            {
                changedDescriptorConnection = std::move(connection);
                return {};
            }

            device.connection = std::move(connection);
            device.rawInputDecoder.close();
            device.rawInputActive = false;
            const Status status = setDeviceConnected(device, true, writer);
            if(!status.ok())
            {
                device.connection.close();
            }
            return status;
        }

        // ------------------------------------------------------------
        // Preserve per-interface order while interfaces open
        // ------------------------------------------------------------

        [[nodiscard]] bool hasPendingRawInputReport(const HidProviderState &provider, std::string_view path) noexcept
        {
            return std::find_if(
                       provider.pendingRawInputReports.begin(),
                       provider.pendingRawInputReports.end(),
                       [path](const PendingRawInputReport &pending)
                       {
                           return pending.path == path;
                       }) != provider.pendingRawInputReports.end();
        }

        [[nodiscard]] std::vector<PendingRawInputReport>::iterator erasePendingRawInputReport(
            HidProviderState &provider,
            std::vector<PendingRawInputReport>::iterator pending) noexcept
        {
            provider.pendingRawInputBytes -= std::min(provider.pendingRawInputBytes, pending->bytes.size());
            return provider.pendingRawInputReports.erase(pending);
        }

        void discardPendingRawInputReports(
            HidProviderState &provider,
            Internal::BackendWriter &writer,
            std::string_view path,
            bool reportDroppedObservations = true,
            std::string_view context = "Pending Raw Input HID reports were discarded during interface setup",
            Code cause = Code::Unknown) noexcept
        {
            std::size_t removedBytes = 0;
            const std::size_t removed = std::erase_if(
                provider.pendingRawInputReports,
                [path, &removedBytes](const PendingRawInputReport &pending)
                {
                    if(pending.path != path)
                    {
                        return false;
                    }
                    removedBytes += pending.bytes.size();
                    return true;
                });
            provider.pendingRawInputBytes -= std::min(provider.pendingRawInputBytes, removedBytes);
            if(removed > 0 && reportDroppedObservations)
            {
                recordDroppedRawInputObservations(writer, path, removed, context, failure(cause));
            }
        }

        [[nodiscard]] Status queuePendingRawInputReport(
            HidProviderState &provider,
            Internal::BackendWriter &writer,
            std::string_view path,
            std::span<const std::byte> report) noexcept
        {
            if(report.size() > HidProviderState::kMaximumReportBytes)
            {
                writer.recordInvalidReport(
                    withInterfacePath(failure(Code::SizeLimitExceeded), path),
                    "The pending Raw Input HID report exceeds the configured byte limit.",
                    Types::BackendKind::Win32Hid);
                writer.markDiscontinuity();
                return {};
            }
            const bool reportCountLimitReached = provider.pendingRawInputReports.size() >= HidProviderState::kMaximumPendingRawInputReports;
            const bool reportByteLimitReached = provider.pendingRawInputBytes > HidProviderState::kMaximumPendingRawInputBytes ||
                                                report.size() > HidProviderState::kMaximumPendingRawInputBytes - provider.pendingRawInputBytes;
            if(reportCountLimitReached || reportByteLimitReached)
            {
                const std::string_view reason = reportCountLimitReached && reportByteLimitReached
                                                    ? "Pending Raw Input HID report queue reached both configured limits"
                                                : reportCountLimitReached ? "Pending Raw Input HID report queue reached its report-count limit"
                                                                          : "Pending Raw Input HID report queue reached its byte limit";
                recordDroppedRawInputObservations(writer, path, 1, reason, failure(Code::SizeLimitExceeded));
                return {};
            }

            try
            {
                PendingRawInputReport pending{};
                pending.path = path;
                pending.bytes.assign(report.begin(), report.end());
                const std::size_t pendingBytes = pending.bytes.size();
                provider.pendingRawInputReports.push_back(std::move(pending));
                provider.pendingRawInputBytes += pendingBytes;
                return {};
            }
            catch(const std::bad_alloc &)
            {
                return failure(Code::OutOfMemory);
            }
            catch(...)
            {
                return failure(Code::Unknown);
            }
        }

        void captureReadyPendingRawInputReports(HidProviderState &provider, Internal::BackendWriter &writer) noexcept
        {
            auto pending = provider.pendingRawInputReports.begin();
            while(pending != provider.pendingRawInputReports.end())
            {
                const auto device = std::find_if(
                    provider.devices.begin(),
                    provider.devices.end(),
                    [&pending](const HidProviderDevice &candidate)
                    {
                        return candidate.path == pending->path;
                    });
                if(device == provider.devices.end())
                {
                    if(hasPendingHidOpen(provider, pending->path))
                    {
                        // Keep this interface's FIFO while other ready interfaces continue.
                        ++pending;
                        continue;
                    }
                    recordDroppedRawInputObservations(
                        writer,
                        pending->path,
                        1,
                        "Pending Raw Input HID report discarded because its interface was no longer discovered",
                        failure(Code::NotFound));
                    pending = erasePendingRawInputReport(provider, pending);
                    continue;
                }

                if(device->connection.isOpen())
                {
                    // Direct HID owns this interface; buffered Raw Input copies are redundant.
                    pending = erasePendingRawInputReport(provider, pending);
                    continue;
                }
                if(!device->rawInputActive)
                {
                    if(hasPendingHidOpen(provider, pending->path))
                    {
                        // Defer this interface without blocking ready devices behind it.
                        ++pending;
                        continue;
                    }
                    recordDroppedRawInputObservations(
                        writer,
                        pending->path,
                        1,
                        "Pending Raw Input HID report discarded because its decoder was inactive",
                        failure(Code::NotOpen));
                    pending = erasePendingRawInputReport(provider, pending);
                    continue;
                }

                captureDeviceReport(*device, provider, writer, pending->bytes);
                pending = erasePendingRawInputReport(provider, pending);
            }
        }

        // ------------------------------------------------------------
        // Apply open results and reconcile device snapshots
        // ------------------------------------------------------------

        [[nodiscard]] const GameWIP::HID::Types::DeviceInfo *currentHidDevice(const HidProviderState &provider, std::string_view path) noexcept
        {
            const auto device = std::find_if(
                provider.discoveredDevices.begin(),
                provider.discoveredDevices.end(),
                [path](const GameWIP::HID::Types::DeviceInfo &candidate)
                {
                    return candidate.path == path;
                });
            return device == provider.discoveredDevices.end() ? nullptr : &*device;
        }

        [[nodiscard]] Status queueHidOpenOrRecordDrop(
            HidProviderState &provider,
            Internal::BackendWriter &writer,
            const GameWIP::HID::Types::DeviceInfo &device,
            HidOpenKind kind) noexcept
        {
            const Status status = queueHidOpen(provider, device, kind);
            if(status.ok())
            {
                return {};
            }
            if(status.code() == Code::OutOfMemory)
            {
                return status;
            }

            recordDroppedRawInputObservations(writer, device.path, 1, "HID interface setup could not be queued", status);
            discardPendingRawInputReports(
                provider,
                writer,
                device.path,
                true,
                "Pending Raw Input HID reports discarded after interface setup could not be queued",
                status.code());
            return {};
        }

        [[nodiscard]] Status applyDirectHidOpenResult(
            HidProviderState &provider,
            const GameWIP::HID::Types::DeviceInfo &nativeInfo,
            HidOpenResult &result,
            std::vector<HidProviderDevice>::iterator existing,
            Internal::BackendWriter &writer) noexcept
        {
            if(!result.connection.isOpen())
            {
                return failure(Code::NotOpen);
            }
            if(existing == provider.devices.end())
            {
                const Status registered = registerHidDevice(provider, nativeInfo, writer, &result.connection, nullptr, result.logicalPersistentKey);
                if(!registered.ok())
                {
                    if(registered.code() == Code::Unsupported)
                    {
                        writer.recordBackendFailure(
                            Types::BackendKind::Win32Hid,
                            withInterfacePath(registered, result.device.path),
                            "HID interface is unsupported for input capture");
                        discardPendingRawInputReports(
                            provider,
                            writer,
                            result.device.path,
                            true,
                            "Pending Raw Input HID reports discarded after the interface was found to have no Input reports",
                            registered.code());
                        return {};
                    }
                    if(registered.code() == Code::SizeLimitExceeded)
                    {
                        recordDroppedRawInputObservations(
                            writer,
                            result.device.path,
                            1,
                            "HID interface exceeded a configured device or descriptor limit during registration",
                            registered);
                        discardPendingRawInputReports(
                            provider,
                            writer,
                            result.device.path,
                            true,
                            "Pending Raw Input HID reports discarded after device registration was rejected",
                            registered.code());
                        return {};
                    }
                    if(registered.code() == Code::OutOfMemory)
                    {
                        discardPendingRawInputReports(
                            provider,
                            writer,
                            result.device.path,
                            true,
                            "Pending Raw Input HID reports discarded after device registration ran out of memory",
                            registered.code());
                        return registered;
                    }
                    writer.recordBackendFailure(
                        Types::BackendKind::Win32Hid,
                        withInterfacePath(registered, result.device.path),
                        "Failed to register the prepared HID interface");
                    discardPendingRawInputReports(
                        provider,
                        writer,
                        result.device.path,
                        true,
                        "Pending Raw Input HID reports discarded after device registration failed",
                        registered.code());
                    return {};
                }
            }
            else if(!existing->connection.isOpen())
            {
                const Types::DeviceId deviceId = existing->inputDevice;
                const bool wasConnected = existing->connected;
                GameWIP::HID::DeviceConnection changedDescriptorConnection{};
                Status reopened = reopenHidDevice(*existing, writer, result.connection, changedDescriptorConnection);
                if(reopened.ok() && changedDescriptorConnection.isOpen())
                {
                    reopened = replaceHidDevice(provider, existing, nativeInfo, changedDescriptorConnection, result.logicalPersistentKey, writer);
                }
                if(!reopened.ok())
                {
                    if(reopened.code() == Code::OutOfMemory)
                    {
                        discardPendingRawInputReports(
                            provider,
                            writer,
                            result.device.path,
                            true,
                            "Pending Raw Input HID reports discarded after interface reopen ran out of memory",
                            reopened.code());
                        return reopened;
                    }
                    if(wasConnected)
                    {
                        writer.markDiscontinuity();
                    }
                    writer.recordBackendFailure(
                        Types::BackendKind::Win32Hid,
                        withInterfacePath(reopened, result.device.path),
                        "Failed to publish the prepared HID interface",
                        deviceId);
                }
            }

            discardPendingRawInputReports(provider, writer, result.device.path, false);
            return {};
        }

        [[nodiscard]] Status applyRawInputOpenResult(
            Internal::SystemState &state,
            HidProviderState &provider,
            const GameWIP::HID::Types::DeviceInfo &nativeInfo,
            HidOpenResult &result,
            std::vector<HidProviderDevice>::iterator existing,
            Internal::BackendWriter &writer) noexcept
        {
            if(existing != provider.devices.end() && existing->connection.isOpen())
            {
                discardPendingRawInputReports(provider, writer, result.device.path, false);
                return {};
            }

            const HidDescriptor *descriptor = result.rawInputDecoder.descriptor();
            if(descriptor == nullptr)
            {
                discardPendingRawInputReports(
                    provider,
                    writer,
                    result.device.path,
                    true,
                    "Pending Raw Input HID reports discarded because no parsed descriptor was available",
                    Code::InvalidData);
                return failure(Code::InvalidData);
            }
            if(existing != provider.devices.end())
            {
                if(descriptorFingerprint(*descriptor) != existing->descriptorFingerprint)
                {
                    const auto source = writer.findSource(existing->inputDevice, Types::BackendKind::Win32Hid, existing->sourcePersistentKey);
                    if(source.ok())
                    {
                        const Status removeStatus = writer.removeSource(existing->inputDevice, source.value(), Types::EventCause::SourceChanged);
                        if(!removeStatus.ok())
                        {
                            return removeStatus;
                        }
                    }
                    else if(source.status().code() != Code::NotFound)
                    {
                        return source.status();
                    }
                    provider.devices.erase(existing);
                    existing = provider.devices.end();
                }
                else
                {
                    existing->rawInputDecoder = std::move(result.rawInputDecoder);
                    existing->rawInputActive = true;
                    const Status connected = setDeviceConnected(*existing, true, writer);
                    if(!connected.ok())
                    {
                        existing->rawInputDecoder.close();
                        existing->rawInputActive = false;
                        discardPendingRawInputReports(
                            provider,
                            writer,
                            result.device.path,
                            true,
                            "Pending Raw Input HID reports discarded because the device could not be marked connected",
                            connected.code());
                        return connected;
                    }
                }
            }

            if(existing == provider.devices.end())
            {
                const Status registered =
                    registerHidDevice(provider, nativeInfo, writer, nullptr, &result.rawInputDecoder, result.logicalPersistentKey);
                if(!registered.ok())
                {
                    if(registered.code() == Code::OutOfMemory)
                    {
                        discardPendingRawInputReports(
                            provider,
                            writer,
                            result.device.path,
                            true,
                            "Pending Raw Input HID reports discarded after decoder registration ran out of memory",
                            registered.code());
                        return registered;
                    }
                    writer.recordBackendFailure(
                        Types::BackendKind::Win32Hid,
                        withInterfacePath(registered, result.device.path),
                        "Failed to register the prepared Raw Input HID interface");
                    discardPendingRawInputReports(
                        provider,
                        writer,
                        result.device.path,
                        true,
                        "Pending Raw Input HID reports discarded after decoder registration failed",
                        registered.code());
                    return {};
                }
                existing = std::find_if(
                    provider.devices.begin(),
                    provider.devices.end(),
                    [&result](const HidProviderDevice &candidate)
                    {
                        return candidate.path == result.device.path;
                    });
            }

            if(existing == provider.devices.end())
            {
                return failure(Code::NotFound);
            }
            const Status backendStatus = Internal::setBackendStatus(state, Types::BackendKind::Win32Hid, Types::BackendStatus::Enabled);
            if(!backendStatus.ok())
            {
                return backendStatus;
            }
            if(nativeInfo.accessible)
            {
                return queueHidOpenOrRecordDrop(provider, writer, nativeInfo, HidOpenKind::DeviceConnection);
            }
            return {};
        }

        [[nodiscard]] Status handleHidOpenFailure(
            HidProviderState &provider,
            const GameWIP::HID::Types::DeviceInfo &nativeInfo,
            const HidOpenResult &result,
            std::vector<HidProviderDevice>::iterator existing,
            Internal::BackendWriter &writer) noexcept
        {
            if(result.status.code() == Code::OutOfMemory)
            {
                discardPendingRawInputReports(
                    provider,
                    writer,
                    result.device.path,
                    true,
                    "Pending Raw Input HID reports discarded after interface initialization ran out of memory",
                    result.status.code());
                return result.status;
            }
            if(result.kind == HidOpenKind::DeviceConnection && result.status.code() == Code::Unsupported)
            {
                discardPendingRawInputReports(
                    provider,
                    writer,
                    result.device.path,
                    true,
                    "Pending Raw Input HID reports discarded because the interface was unsupported",
                    result.status.code());
                return {};
            }
            if(result.status.code() == Code::SizeLimitExceeded)
            {
                recordDroppedRawInputObservations(
                    writer,
                    result.device.path,
                    1,
                    "HID interface exceeded a configured device or descriptor limit",
                    result.status);
                discardPendingRawInputReports(
                    provider,
                    writer,
                    result.device.path,
                    true,
                    "Pending Raw Input HID reports discarded because interface initialization exceeded a configured limit",
                    result.status.code());
                return {};
            }

            if(result.kind == HidOpenKind::RawInputDecoder)
            {
                writer.recordBackendFailure(
                    Types::BackendKind::Win32Hid,
                    withInterfacePath(result.status, result.device.path),
                    "Failed to prepare the attached Raw Input HID route");
                try
                {
                    if(provider.rawInputFailedPaths.size() < HidProviderState::kMaximumDevices)
                    {
                        provider.rawInputFailedPaths.push_back(result.device.path);
                    }
                }
                catch(const std::bad_alloc &)
                {
                    discardPendingRawInputReports(
                        provider,
                        writer,
                        result.device.path,
                        true,
                        "Pending Raw Input HID reports discarded after retaining a failed route ran out of memory",
                        Code::OutOfMemory);
                    return failure(Code::OutOfMemory);
                }
                discardPendingRawInputReports(
                    provider,
                    writer,
                    result.device.path,
                    true,
                    "Pending Raw Input HID reports discarded because its decoder route failed to initialize",
                    result.status.code());
                return {};
            }

            writer.recordBackendFailure(
                Types::BackendKind::Win32Hid,
                withInterfacePath(result.status, result.device.path),
                "Failed to initialize or reopen HID interface",
                existing == provider.devices.end() ? Types::DeviceId{} : existing->inputDevice);
            if(hasPendingRawInputReport(provider, result.device.path) &&
               std::find(provider.rawInputFailedPaths.begin(), provider.rawInputFailedPaths.end(), result.device.path) ==
                   provider.rawInputFailedPaths.end())
            {
                return queueHidOpenOrRecordDrop(provider, writer, nativeInfo, HidOpenKind::RawInputDecoder);
            }
            return {};
        }

        [[nodiscard]] Status applyHidOpenResults(Internal::SystemState &state, HidProviderState &provider, Internal::BackendWriter &writer) noexcept
        {
            provider.readyOpenResults.clear();
            {
                std::lock_guard lock{provider.openMutex};
                provider.readyOpenResults.swap(provider.openResults);
                provider.outstandingOpenRequests -= std::min(provider.outstandingOpenRequests, provider.readyOpenResults.size());
            }

            Status firstFailure{};
            for(HidOpenResult &result : provider.readyOpenResults)
            {
                const auto pending = std::find_if(
                    provider.pendingOpenRequests.begin(),
                    provider.pendingOpenRequests.end(),
                    [&result](const PendingHidOpen &candidate)
                    {
                        return candidate.id == result.id && candidate.kind == result.kind && candidate.path == result.device.path;
                    });
                if(pending == provider.pendingOpenRequests.end())
                {
                    continue;
                }
                provider.pendingOpenRequests.erase(pending);

                const GameWIP::HID::Types::DeviceInfo *nativeInfo = currentHidDevice(provider, result.device.path);
                if(nativeInfo == nullptr && result.kind == HidOpenKind::RawInputDecoder)
                {
                    nativeInfo = &result.device;
                }
                if(nativeInfo == nullptr)
                {
                    discardPendingRawInputReports(
                        provider,
                        writer,
                        result.device.path,
                        true,
                        "Pending Raw Input HID reports discarded because the interface disappeared before setup completed",
                        Code::NotFound);
                    continue;
                }

                auto existing = std::find_if(
                    provider.devices.begin(),
                    provider.devices.end(),
                    [&result](const HidProviderDevice &candidate)
                    {
                        return candidate.path == result.device.path;
                    });
                Status status = result.status.ok() ? (result.kind == HidOpenKind::DeviceConnection
                                                          ? applyDirectHidOpenResult(provider, *nativeInfo, result, existing, writer)
                                                          : applyRawInputOpenResult(state, provider, *nativeInfo, result, existing, writer))
                                                   : handleHidOpenFailure(provider, *nativeInfo, result, existing, writer);
                if(!status.ok() && firstFailure.ok())
                {
                    firstFailure = status;
                }
            }
            provider.readyOpenResults.clear();
            captureReadyPendingRawInputReports(provider, writer);
            return firstFailure;
        }

        [[nodiscard]] Status replaceHidDevice(
            HidProviderState &provider,
            std::vector<HidProviderDevice>::iterator existing,
            const GameWIP::HID::Types::DeviceInfo &nativeInfo,
            GameWIP::HID::DeviceConnection &openedConnection,
            std::string_view logicalPersistentKey,
            Internal::BackendWriter &writer) noexcept
        {
            const auto source = writer.findSource(existing->inputDevice, Types::BackendKind::Win32Hid, existing->sourcePersistentKey);
            if(source.ok())
            {
                const Status removeStatus = writer.removeSource(existing->inputDevice, source.value(), Types::EventCause::SourceChanged);
                if(!removeStatus.ok())
                {
                    return removeStatus;
                }
            }
            else if(source.status().code() != Code::NotFound)
            {
                return source.status();
            }

            provider.devices.erase(existing);
            return registerHidDevice(provider, nativeInfo, writer, &openedConnection, nullptr, logicalPersistentKey);
        }

        [[nodiscard]] Status applyHidDeviceSnapshot(
            HidProviderState &provider,
            Internal::BackendWriter &writer,
            std::span<const GameWIP::HID::Types::DeviceInfo> devices) noexcept
        {
            for(HidProviderDevice &binding : provider.devices)
            {
                const auto current = std::find_if(
                    devices.begin(),
                    devices.end(),
                    [&binding](const GameWIP::HID::Types::DeviceInfo &candidate)
                    {
                        return candidate.path == binding.path;
                    });
                if(current == devices.end())
                {
                    if(binding.connected)
                    {
                        const Status status = setDeviceConnected(binding, false, writer);
                        if(!status.ok())
                        {
                            writer.recordBackendFailure(
                                Types::BackendKind::Win32Hid,
                                status,
                                "Failed to publish HID device removal",
                                binding.inputDevice);
                        }
                    }
                    binding.connection.close();
                    binding.rawInputDecoder.close();
                    binding.rawInputActive = false;
                }
            }

            std::erase_if(
                provider.pendingOpenRequests,
                [&devices](const PendingHidOpen &pending)
                {
                    return std::find_if(
                               devices.begin(),
                               devices.end(),
                               [&pending](const GameWIP::HID::Types::DeviceInfo &candidate)
                               {
                                   return candidate.path == pending.path;
                               }) == devices.end();
                });
            std::size_t removedPendingBytes = 0;
            static_cast<void>(std::erase_if(
                provider.pendingRawInputReports,
                [&devices, &removedPendingBytes, &writer](const PendingRawInputReport &pending)
                {
                    const bool removed = std::find_if(
                                             devices.begin(),
                                             devices.end(),
                                             [&pending](const GameWIP::HID::Types::DeviceInfo &candidate)
                                             {
                                                 return candidate.path == pending.path;
                                             }) == devices.end();
                    if(removed)
                    {
                        removedPendingBytes += pending.bytes.size();
                        recordDroppedRawInputObservations(
                            writer,
                            pending.path,
                            1,
                            "Pending Raw Input HID report discarded because its interface disappeared from enumeration",
                            failure(Code::NotFound));
                    }
                    return removed;
                }));
            provider.pendingRawInputBytes -= std::min(provider.pendingRawInputBytes, removedPendingBytes);

            for(const GameWIP::HID::Types::DeviceInfo &nativeInfo : devices)
            {
                const auto existing = std::find_if(
                    provider.devices.begin(),
                    provider.devices.end(),
                    [&nativeInfo](const HidProviderDevice &candidate)
                    {
                        return candidate.path == nativeInfo.path;
                    });
                if(existing == provider.devices.end())
                {
                    if(!nativeInfo.accessible)
                    {
                        continue;
                    }
                    if(provider.devices.size() >= HidProviderState::kMaximumDevices)
                    {
                        if(!provider.sizeLimitReported)
                        {
                            recordDroppedRawInputObservations(
                                writer,
                                nativeInfo.path,
                                1,
                                "HID device was not initialized because the provider device limit was reached",
                                failure(Code::SizeLimitExceeded));
                            provider.sizeLimitReported = true;
                        }
                        continue;
                    }
                    const Status status = queueHidOpenOrRecordDrop(provider, writer, nativeInfo, HidOpenKind::DeviceConnection);
                    if(!status.ok())
                    {
                        return status;
                    }
                    continue;
                }

                if(!nativeInfo.accessible || existing->connection.isOpen())
                {
                    continue;
                }
                const Status status = queueHidOpenOrRecordDrop(provider, writer, nativeInfo, HidOpenKind::DeviceConnection);
                if(!status.ok())
                {
                    return status;
                }
            }
            return {};
        }

        // ------------------------------------------------------------
        // Decode and publish reports
        // ------------------------------------------------------------

        [[nodiscard]] std::optional<Types::Value> decodedValue(const GameWIP::HID::Types::DecodedInputValue &decoded) noexcept
        {
            switch(decoded.kind)
            {
            case GameWIP::HID::Types::InputValueKind::Boolean:
                return Types::Value{decoded.rawValue != 0};
            case GameWIP::HID::Types::InputValueKind::SignedInteger:
                return Types::Value{std::bit_cast<std::int64_t>(decoded.rawValue)};
            case GameWIP::HID::Types::InputValueKind::UnsignedInteger:
                return Types::Value{decoded.rawValue};
            case GameWIP::HID::Types::InputValueKind::Null:
                return Types::Value{std::monostate{}};
            }
            return std::nullopt;
        }

        void captureDeviceReport(
            HidProviderDevice &device,
            HidProviderState &provider,
            Internal::BackendWriter &writer,
            std::span<const std::byte> reportBytes) noexcept
        {
            const auto retainRawReport = [&writer, &device, reportBytes](std::span<const Types::HidFieldValue> fields) noexcept
            {
                writer.appendRawReport(device.inputDevice, Types::BackendKind::Win32Hid, device.sourcePersistentKey, reportBytes, fields);
            };

            const HidDescriptor *descriptor = device.rawInputActive ? device.rawInputDecoder.descriptor() : device.connection.descriptor();
            if(descriptor == nullptr)
            {
                writer.recordInvalidReport(
                    Code::NotOpen,
                    "The HID descriptor is unavailable during capture.",
                    Types::BackendKind::Win32Hid,
                    device.inputDevice);
                retainRawReport({});
                return;
            }

            if(reportBytes.empty() && descriptor->usesReportIds)
            {
                writer.recordInvalidReport(
                    Code::InvalidData,
                    "The numbered HID Input report is missing its report ID.",
                    Types::BackendKind::Win32Hid,
                    device.inputDevice);
                retainRawReport({});
                return;
            }

            const auto decoded = device.rawInputActive ? device.rawInputDecoder.decodeInputReport(reportBytes, provider.decodedValues)
                                                       : device.connection.decodeInputReport(reportBytes, provider.decodedValues);
            if(!decoded.ok())
            {
                const Status &decodeStatus = decoded.status();
                writer.recordInvalidReport(
                    decodeStatus,
                    "The HID Input report could not be decoded.",
                    Types::BackendKind::Win32Hid,
                    device.inputDevice);
                retainRawReport({});
                return;
            }

            const std::uint8_t reportId = descriptor->usesReportIds ? std::to_integer<std::uint8_t>(reportBytes.front()) : 0;
            const auto reportBinding = std::find_if(
                device.reports.begin(),
                device.reports.end(),
                [reportId](const HidReportBinding &candidate)
                {
                    return candidate.reportId == reportId;
                });
            if(reportBinding == device.reports.end() || decoded.value() != reportBinding->elementCount ||
               reportBinding->elementOffset > device.elements.size() ||
               reportBinding->elementCount > device.elements.size() - reportBinding->elementOffset)
            {
                writer.recordInvalidReport(
                    Code::InvalidData,
                    "The HID decoder output does not match the registered report layout.",
                    Types::BackendKind::Win32Hid,
                    device.inputDevice);
                retainRawReport({});
                return;
            }

            // Validate the entire parsed layout before publishing any element values.
            for(std::size_t index = 0; index < decoded.value(); ++index)
            {
                const GameWIP::HID::Types::DecodedInputValue &value = provider.decodedValues[index];
                const HidElementBinding &element = device.elements[reportBinding->elementOffset + index];
                if(value.fieldIndex != element.fieldIndex || value.valueIndex != element.valueIndex ||
                   element.fieldIndex >= descriptor->fields.size() || element.valueIndex >= descriptor->fields[element.fieldIndex].reportCount ||
                   !decodedValue(value).has_value())
                {
                    writer.recordInvalidReport(
                        Code::InvalidData,
                        "The HID decoder output does not match the registered Input elements.",
                        Types::BackendKind::Win32Hid,
                        device.inputDevice);
                    retainRawReport({});
                    return;
                }
            }

            const Types::Timestamp timestamp{.receivedAt = Types::Clock::now()};
            if(writer.capturesParsedHidFields())
            {
                provider.fieldScratch.clear();
            }

            // BackendWriter records rejected element publications in session diagnostics.
            for(std::size_t index = 0; index < decoded.value(); ++index)
            {
                const GameWIP::HID::Types::DecodedInputValue &value = provider.decodedValues[index];
                const HidElementBinding &element = device.elements[reportBinding->elementOffset + index];
                const std::optional<Types::Value> inputValue = decodedValue(value);
                if(!inputValue.has_value())
                {
                    writer.recordInvalidReport(
                        Code::InvalidData,
                        "The HID decoder output contains an unsupported Input value kind.",
                        Types::BackendKind::Win32Hid,
                        device.inputDevice);
                    retainRawReport({});
                    return;
                }

                if(writer.capturesParsedHidFields())
                {
                    const HidField &field = descriptor->fields[element.fieldIndex];
                    const std::optional<HidUsage> usage = GameWIP::HID::usageAt(*descriptor, field, element.valueIndex);
                    if(usage.has_value())
                    {
                        Types::HidControlId identity{
                            .usagePage = usage->page,
                            .usage = usage->id,
                            .collection = field.collection,
                            .reportId = field.reportId,
                            .component = element.valueIndex,
                        };
                        bool validIdentity = true;
                        if(element.valueIsUsageSelector)
                        {
                            if(value.rawValue == 0 || value.rawValue > std::numeric_limits<std::uint16_t>::max() || identity.usagePage == 0)
                            {
                                validIdentity = false;
                            }
                            else
                            {
                                identity.usage = static_cast<std::uint32_t>(value.rawValue);
                            }
                        }
                        if(validIdentity && identity.isValid())
                        {
                            provider.fieldScratch.push_back({.identity = identity, .value = *inputValue});
                        }
                    }
                }

                if(value.kind == GameWIP::HID::Types::InputValueKind::Null)
                {
                    static_cast<void>(writer.invalidate(element.id, timestamp, Types::EventCause::Reported));
                }
                else
                {
                    static_cast<void>(writer.report(element.id, *inputValue, element.relative, timestamp, Types::EventCause::Reported, false));
                }
            }

            retainRawReport(
                writer.capturesParsedHidFields() ? std::span<const Types::HidFieldValue>{provider.fieldScratch}
                                                 : std::span<const Types::HidFieldValue>{});
        }

        [[nodiscard]] Status captureHidReports(HidProviderState &provider, Internal::BackendWriter &writer) noexcept
        {
            if(provider.devices.empty())
            {
                return {};
            }

            // Drain available reports in rotating device order within the frame budget.
            std::size_t remaining = kMaximumReportsPerCapture;
            std::size_t startIndex = provider.nextDeviceIndex % provider.devices.size();
            bool madeProgress = true;
            while(remaining != 0 && madeProgress)
            {
                madeProgress = false;
                for(std::size_t offset = 0; offset < provider.devices.size() && remaining != 0; ++offset)
                {
                    HidProviderDevice &device = provider.devices[(startIndex + offset) % provider.devices.size()];
                    if(!device.connected || !device.connection.isOpen())
                    {
                        continue;
                    }
                    if(device.elements.empty() && !writer.capturesRawReports())
                    {
                        continue;
                    }

                    const auto read = device.connection.readInput(device.reportBuffer, std::chrono::milliseconds::zero());
                    if(!read.ok())
                    {
                        if(read.status().code() == Code::WouldBlock || read.status().code() == Code::TimedOut ||
                           read.status().code() == Code::Interrupted)
                        {
                            continue;
                        }
                        if(read.status().code() == Code::ResourceBusy)
                        {
                            writer.markDiscontinuity();
                            continue;
                        }

                        if(read.status().code() == Code::InvalidData)
                        {
                            writer.recordInvalidReport(
                                read.status().code(),
                                "The HID transport returned an Input report outside its descriptor.",
                                Types::BackendKind::Win32Hid,
                                device.inputDevice);
                            continue;
                        }

                        writer.markDiscontinuity();
                        writer.recordBackendFailure(
                            Types::BackendKind::Win32Hid,
                            withInterfacePath(read.status(), device.path),
                            "HID Input report read failed",
                            device.inputDevice);
                        const Status connectionStatus = setDeviceConnected(device, false, writer);
                        device.connection.close();
                        if(!connectionStatus.ok())
                        {
                            writer.recordBackendFailure(
                                Types::BackendKind::Win32Hid,
                                connectionStatus,
                                "Failed to publish HID read disconnect",
                                device.inputDevice);
                        }
                        continue;
                    }

                    madeProgress = true;
                    --remaining;
                    captureDeviceReport(device, provider, writer, std::span<const std::byte>{device.reportBuffer}.first(read.value()));
                }
            }

            // A full budget means this capture may have left reports unread.
            if(remaining == 0)
            {
                writer.markDiscontinuity();
            }

            // Start the next capture at a different device for fairness.
            provider.nextDeviceIndex = (startIndex + 1U) % provider.devices.size();
            return {};
        }
    } // namespace

    // ------------------------------------------------------------
    // Raw Input fallback entry points
    // ------------------------------------------------------------

    Status processRawInputHidReport(
        Internal::SystemState &state,
        HidProviderState &provider,
        const GameWIP::HID::Types::DeviceInfo &nativeInfo,
        std::span<const std::byte> report) noexcept
    {
        if(nativeInfo.path.empty() || report.empty())
        {
            state.recordInvalidReport(
                Code::InvalidData,
                "The Raw Input HID report has no interface path or report bytes.",
                Types::BackendKind::Win32Hid);
            return {};
        }

        const auto findDevice = [&provider, &nativeInfo]
        {
            return std::find_if(
                provider.devices.begin(),
                provider.devices.end(),
                [&nativeInfo](const HidProviderDevice &candidate)
                {
                    return candidate.path == nativeInfo.path;
                });
        };

        auto existing = findDevice();
        if(existing != provider.devices.end() && existing->connection.isOpen())
        {
            // Direct HID already owns this interface. The Raw Input copy is only a fallback.
            return {};
        }

        Internal::BackendWriter writer{state};
        const auto failedPath = std::find(provider.rawInputFailedPaths.begin(), provider.rawInputFailedPaths.end(), nativeInfo.path);
        if(existing != provider.devices.end() && existing->rawInputActive)
        {
            if(!existing->connected)
            {
                const Status connected = setDeviceConnected(*existing, true, writer);
                if(!connected.ok())
                {
                    return connected;
                }
            }
            if(provider.pendingRawInputReports.empty())
            {
                captureDeviceReport(*existing, provider, writer, report);
                return {};
            }

            const Status queued = queuePendingRawInputReport(provider, writer, nativeInfo.path, report);
            if(!queued.ok())
            {
                return queued;
            }
            captureReadyPendingRawInputReports(provider, writer);
            return {};
        }
        if(failedPath != provider.rawInputFailedPaths.end())
        {
            return {};
        }
        if(!hasPendingHidOpen(provider, nativeInfo.path))
        {
            const Status queuedOpen = queueHidOpen(provider, nativeInfo, HidOpenKind::RawInputDecoder);
            if(!queuedOpen.ok())
            {
                if(queuedOpen.code() == Code::OutOfMemory)
                {
                    return queuedOpen;
                }
                recordDroppedRawInputObservations(
                    writer,
                    nativeInfo.path,
                    1,
                    "Raw Input HID report discarded because interface setup could not be queued",
                    queuedOpen);
                return {};
            }
        }

        const Status queuedReport = queuePendingRawInputReport(provider, writer, nativeInfo.path, report);
        if(!queuedReport.ok())
        {
            return queuedReport;
        }
        captureReadyPendingRawInputReports(provider, writer);
        return {};
    }

    void disconnectRawInputHidDevice(Internal::SystemState &state, HidProviderState &provider, std::string_view path) noexcept
    {
        Internal::BackendWriter writer{state};
        std::erase_if(
            provider.pendingOpenRequests,
            [path](const PendingHidOpen &pending)
            {
                return pending.path == path;
            });
        discardPendingRawInputReports(
            provider,
            writer,
            path,
            true,
            "Pending Raw Input HID reports discarded because the interface disconnected",
            Code::Cancelled);

        auto failedPath = std::find(provider.rawInputFailedPaths.begin(), provider.rawInputFailedPaths.end(), path);
        if(failedPath != provider.rawInputFailedPaths.end())
        {
            provider.rawInputFailedPaths.erase(failedPath);
        }

        const auto device = std::find_if(
            provider.devices.begin(),
            provider.devices.end(),
            [path](const HidProviderDevice &candidate)
            {
                return candidate.path == path;
            });
        if(device != provider.devices.end() && device->rawInputActive)
        {
            const Status status = setDeviceConnected(*device, false, writer);
            device->rawInputDecoder.close();
            device->rawInputActive = false;
            if(!status.ok())
            {
                state.recordBackendFailure(Types::BackendKind::Win32Hid, device->inputDevice, "Failed to publish Raw Input HID removal", status);
            }
        }

        captureReadyPendingRawInputReports(provider, writer);
    }

    void detachRawInputHidDevices(Internal::SystemState &state, HidProviderState &provider) noexcept
    {
        Internal::BackendWriter writer{state};
        for(HidProviderDevice &device : provider.devices)
        {
            if(!device.rawInputActive)
            {
                continue;
            }

            const Status status = setDeviceConnected(device, false, writer);
            device.rawInputDecoder.close();
            device.rawInputActive = false;
            if(!status.ok())
            {
                state.recordBackendFailure(Types::BackendKind::Win32Hid, device.inputDevice, "Failed to detach the Raw Input HID route", status);
            }
        }
        std::erase_if(
            provider.pendingOpenRequests,
            [](const PendingHidOpen &pending)
            {
                return pending.kind == HidOpenKind::RawInputDecoder;
            });
        for(const PendingRawInputReport &pending : provider.pendingRawInputReports)
        {
            recordDroppedRawInputObservations(
                writer,
                pending.path,
                1,
                "Pending Raw Input HID report discarded because its backend detached",
                failure(Code::Cancelled));
        }
        provider.pendingRawInputReports.clear();
        provider.pendingRawInputBytes = 0;
        provider.rawInputFailedPaths.clear();

        const Types::BackendStatus status = provider.monitorEnabled ? Types::BackendStatus::Enabled : Types::BackendStatus::Unavailable;
        const std::string_view detail = provider.monitorEnabled ? std::string_view{} : std::string_view{"HID enumeration is unavailable"};
        const GameWIP::Status::Types::Status updateStatus = Internal::setBackendStatus(state, Types::BackendKind::Win32Hid, status, detail);
        if(!updateStatus.ok())
        {
            state.recordBackendFailure(Types::BackendKind::Win32Hid, std::nullopt, "Failed to restore HID backend status after detach", updateStatus);
        }
    }

    // ------------------------------------------------------------
    // Provider initialization and polling
    // ------------------------------------------------------------

    Status initializeHidProvider(Internal::SystemState &state, HidSystemProviderState &provider, Internal::BackendWriter &writer) noexcept
    {
        static_cast<void>(writer);
        provider.hid.systemState = &state;
        const auto result = provider.hid.monitor.open();
        provider.hid.monitorEnabled = result.ok();
        if(!result.ok())
        {
            return result.status();
        }

        const Status workerStatus = startHidOpenWorker(provider.hid);
        if(!workerStatus.ok())
        {
            provider.hid.monitor.close();
            provider.hid.monitorEnabled = false;
            return workerStatus;
        }
        return {};
    }

    void shutdownHidProvider(HidSystemProviderState &provider) noexcept
    {
        provider.hid.monitor.close();
        provider.hid.monitorEnabled = false;
        stopHidOpenWorker(provider.hid);
        for(HidProviderDevice &device : provider.hid.devices)
        {
            device.connection.close();
            device.rawInputDecoder.close();
        }
        provider.hid.devices.clear();
        provider.hid.discoveredDevices.clear();
        provider.hid.decodedValues.clear();
        provider.hid.fieldScratch.clear();
        provider.hid.rawInputFailedPaths.clear();
        provider.hid.pendingOpenRequests.clear();
        provider.hid.pendingRawInputReports.clear();
        provider.hid.pendingRawInputBytes = 0;
        provider.hid.systemState = nullptr;
        provider.hid.nextDeviceIndex = 0;
        provider.hid.sizeLimitReported = false;
    }

    Status pollHidProvider(HidSystemProviderState &provider, Internal::BackendWriter &writer) noexcept
    {
        HidProviderState &hid = provider.hid;
        Status firstFailure{};
        bool hasUpdatedSnapshot = false;
        if(hid.monitorEnabled)
        {
            const auto update = hid.monitor.poll(hid.discoveredDevices);
            if(!update.ok())
            {
                firstFailure = update.status();
            }
            else
            {
                hasUpdatedSnapshot = update.value();
                if(hasUpdatedSnapshot)
                {
                    for(GameWIP::HID::Types::DeviceInfo &device : hid.discoveredDevices)
                    {
                        canonicalizeDeviceInterfacePath(device.path);
                    }
                }
            }
        }
        if(!firstFailure.ok())
        {
            writer.recordBackendFailure(Types::BackendKind::Win32Hid, firstFailure, "HID device discovery failed");
        }
        else if(hasUpdatedSnapshot)
        {
            firstFailure = applyHidDeviceSnapshot(hid, writer, hid.discoveredDevices);
        }

        if(hid.systemState == nullptr)
        {
            return failure(Code::InvalidArgument);
        }

        const Status openStatus = applyHidOpenResults(*hid.systemState, hid, writer);
        if(firstFailure.ok() && !openStatus.ok())
        {
            firstFailure = openStatus;
        }

        const Status captureStatus = captureHidReports(hid, writer);
        return firstFailure.ok() ? captureStatus : firstFailure;
    }

    namespace
    {
        [[nodiscard]] Status captureHidProvider(Internal::BackendWriter &writer, void *context) noexcept
        {
            auto *provider = static_cast<HidSystemProviderState *>(context);
            return provider == nullptr ? failure(Code::InvalidArgument) : pollHidProvider(*provider, writer);
        }

        Status stopHidProvider(void *context) noexcept
        {
            if(auto *provider = static_cast<HidSystemProviderState *>(context); provider != nullptr)
            {
                shutdownHidProvider(*provider);
            }
            return {};
        }
    } // namespace

    Status registerHidProvider(Internal::SystemState &state) noexcept
    {
        try
        {
            auto provider = std::make_shared<HidSystemProviderState>();
            provider->hid.devices.reserve(HidProviderState::kMaximumDevices);

            const auto registration = Internal::registerProvider(
                state,
                GameWIP::Input::Internal::Backends::Hooks{
                    .capture = &captureHidProvider,
                    .stop = &stopHidProvider,
                    .backend = Types::BackendKind::Win32Hid,
                    .priorities = Internal::Backends::Hid::Win32::kPriorities,
                    .failureContext = "HID capture or enumeration failed",
                    .context = provider.get(),
                },
                provider);
            if(!registration.ok())
            {
                return registration.status();
            }

            Internal::BackendWriter writer{state};
            const Status initialization = initializeHidProvider(state, *provider, writer);
            if(!initialization.ok())
            {
                shutdownHidProvider(*provider);
                const Status unregisterStatus = Internal::unregisterProvider(state, registration.value());
                if(!unregisterStatus.ok())
                {
                    state.recordBackendFailure(
                        Types::BackendKind::Win32Hid,
                        std::nullopt,
                        "Failed to unregister HID provider after initialization failed",
                        unregisterStatus);
                    return unregisterStatus;
                }
                return initialization;
            }

            const std::string_view detail =
                provider->hid.sizeLimitReported ? std::string_view{"The HID provider limit was reached"} : std::string_view{};
            return Internal::setBackendStatus(state, Types::BackendKind::Win32Hid, Types::BackendStatus::Enabled, detail);
        }
        catch(const std::bad_alloc &)
        {
            return failure(Code::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Platform::Win32
