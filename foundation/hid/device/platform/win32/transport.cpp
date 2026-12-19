/// @file transport.cpp
/// @brief Win32 discovery and report transport for HID devices.

#include "hid/device/platform/backend.h"
#include "hid/device/platform/win32/internal/raw_input_decoder.h"
#include "hid/descriptor.h"
#include "hid/report.h"
#include "unicode/unicode.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>

namespace GameWIP::HID::Platform
{
    /// ------------------------------------------------------------
    /// Win32 resource and error helpers
    /// ------------------------------------------------------------

    namespace
    {
        using GameWIP::Status::Types::Code;
        using GameWIP::Status::Types::Status;
        using InfoResult = GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>>;
        using OpenResult = GameWIP::Status::Types::Result<OpenedDevice>;
        using SizeResult = GameWIP::Status::Types::Result<std::size_t>;

        constexpr std::size_t kMaximumNativeFields = 12288;
        constexpr std::size_t kMaximumNativeCollections = 4096;

        [[nodiscard]] Status failure(Code code, std::string_view message = {}) noexcept
        {
            return Status::withDiagnostic(code, message);
        }

        [[nodiscard]] Code errorCode(DWORD error, Code fallback) noexcept
        {
            switch(error)
            {
            case ERROR_ACCESS_DENIED:
            case ERROR_PRIVILEGE_NOT_HELD:
                return Code::PermissionDenied;
            case ERROR_FILE_NOT_FOUND:
            case ERROR_PATH_NOT_FOUND:
            case ERROR_DEVICE_NOT_CONNECTED:
                return Code::NotFound;
            case ERROR_OPERATION_ABORTED:
                return Code::Interrupted;
            case ERROR_NOT_ENOUGH_MEMORY:
            case ERROR_OUTOFMEMORY:
                return Code::OutOfMemory;
            default:
                return fallback;
            }
        }

        [[nodiscard]] Status nativeFailure(Code fallback, std::string_view operation) noexcept
        {
            const DWORD error = GetLastError();
            return Status::withDiagnostic(
                errorCode(error, fallback),
                GameWIP::Status::Types::NativeCode{GameWIP::Status::Types::NativeCodeDomain::Win32Error, error},
                operation);
        }

        class UniqueHandle final
        {
        public:
            explicit UniqueHandle(HANDLE value = INVALID_HANDLE_VALUE) noexcept
                : value_(value)
            {
            }

            ~UniqueHandle()
            {
                reset();
            }

            UniqueHandle(const UniqueHandle &) = delete;
            UniqueHandle &operator=(const UniqueHandle &) = delete;

            UniqueHandle(UniqueHandle &&other) noexcept
                : value_(std::exchange(other.value_, INVALID_HANDLE_VALUE))
            {
            }

            UniqueHandle &operator=(UniqueHandle &&other) noexcept
            {
                if(this != &other)
                {
                    reset(std::exchange(other.value_, INVALID_HANDLE_VALUE));
                }
                return *this;
            }

            [[nodiscard]] HANDLE get() const noexcept
            {
                return value_;
            }

            [[nodiscard]] bool valid() const noexcept
            {
                return value_ != nullptr && value_ != INVALID_HANDLE_VALUE;
            }

            [[nodiscard]] HANDLE release() noexcept
            {
                return std::exchange(value_, INVALID_HANDLE_VALUE);
            }

            void reset(HANDLE value = INVALID_HANDLE_VALUE) noexcept
            {
                if(valid())
                {
                    CloseHandle(value_);
                }
                value_ = value;
            }

        private:
            HANDLE value_ = INVALID_HANDLE_VALUE;
        };

        class PreparsedData final
        {
        public:
            ~PreparsedData()
            {
                if(value_ != nullptr)
                {
                    HidD_FreePreparsedData(value_);
                }
            }

            PreparsedData(const PreparsedData &) = delete;
            PreparsedData &operator=(const PreparsedData &) = delete;

            PreparsedData() = default;

            [[nodiscard]] PHIDP_PREPARSED_DATA *put() noexcept
            {
                return &value_;
            }

            [[nodiscard]] PHIDP_PREPARSED_DATA get() const noexcept
            {
                return value_;
            }

            [[nodiscard]] PHIDP_PREPARSED_DATA release() noexcept
            {
                return std::exchange(value_, nullptr);
            }

        private:
            PHIDP_PREPARSED_DATA value_ = nullptr;
        };

        [[nodiscard]] std::string toUtf8(std::wstring_view value)
        {
            if(value.empty())
            {
                return {};
            }

            std::vector<char16_t> utf16(value.size());
            std::transform(
                value.begin(),
                value.end(),
                utf16.begin(),
                [](wchar_t codeUnit)
                {
                    return static_cast<char16_t>(codeUnit);
                });

            const auto measured = GameWIP::Unicode::Utf16::measureToUtf8(utf16);
            if(measured.outcome != GameWIP::Unicode::Types::MeasureOutcome::Measured)
            {
                return {};
            }

            std::string result(measured.requiredBytes, '\0');
            const auto converted = GameWIP::Unicode::Utf16::convertToUtf8(utf16, result);
            if(converted.outcome != GameWIP::Unicode::Types::ConversionOutcome::Converted || converted.bytesWritten != result.size())
            {
                return {};
            }
            return result;
        }

        [[nodiscard]] std::string hidString(HANDLE device, BOOLEAN(WINAPI *query)(HANDLE, PVOID, ULONG))
        {
            std::array<wchar_t, 256> buffer{};
            if(!query(device, buffer.data(), static_cast<ULONG>(buffer.size() * sizeof(wchar_t))))
            {
                return {};
            }
            buffer.back() = L'\0';
            return toUtf8(std::wstring_view(buffer.data()));
        }

        [[nodiscard]] bool queryCapabilities(HANDLE device, PreparsedData &preparsed, HIDP_CAPS &capabilities) noexcept
        {
            if(!HidD_GetPreparsedData(device, preparsed.put()))
            {
                return false;
            }
            return HidP_GetCaps(preparsed.get(), &capabilities) == HIDP_STATUS_SUCCESS;
        }

        [[nodiscard]] HANDLE openHidHandle(std::wstring_view path, DWORD access)
        {
            const std::wstring terminated(path);
            return CreateFileW(terminated.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        }

        [[nodiscard]] std::uint32_t fieldFlags(USHORT raw) noexcept
        {
            return static_cast<std::uint32_t>(raw);
        }

        /// ------------------------------------------------------------
        /// Native descriptor conversion
        /// ------------------------------------------------------------

        struct NativeReportFields
        {
            Types::ReportLayout layout{};
            std::vector<std::uint32_t> fields{};
        };

        [[nodiscard]] std::size_t findNativeReport(
            const std::vector<NativeReportFields> &reports,
            Types::ReportType type,
            std::uint8_t reportId) noexcept
        {
            for(std::size_t index = 0; index < reports.size(); ++index)
            {
                if(reports[index].layout.type == type && reports[index].layout.reportId == reportId)
                {
                    return index;
                }
            }
            return reports.size();
        }

        [[nodiscard]] std::size_t ensureNativeReport(
            std::vector<NativeReportFields> &reports,
            Types::ReportType type,
            std::uint8_t reportId,
            USHORT nativeReportBytes)
        {
            const std::size_t existing = findNativeReport(reports, type, reportId);
            if(existing != reports.size())
            {
                return existing;
            }

            NativeReportFields report{};
            report.layout.type = type;
            report.layout.reportId = reportId;
            report.layout.bitLength = nativeReportBytes == 0 ? 0 : static_cast<std::uint64_t>(nativeReportBytes - 1U) * 8U;
            report.layout.bitLengthKnown = false;
            reports.push_back(std::move(report));
            return reports.size() - 1;
        }

        [[nodiscard]] bool appendNativeButtonField(
            Types::Descriptor &descriptor,
            std::vector<NativeReportFields> &reports,
            Types::ReportType type,
            USHORT nativeReportBytes,
            const HIDP_BUTTON_CAPS &caps)
        {
            const USAGE firstUsage = caps.IsRange ? caps.Range.UsageMin : caps.NotRange.Usage;
            const USAGE lastUsage = caps.IsRange ? caps.Range.UsageMax : firstUsage;
            if(lastUsage < firstUsage || caps.LinkCollection >= descriptor.collections.size() || descriptor.fields.size() >= kMaximumNativeFields)
            {
                return false;
            }

            const std::size_t reportIndex = ensureNativeReport(reports, type, caps.ReportID, nativeReportBytes);
            const std::size_t usageOffset = descriptor.usageRanges.size();
            descriptor.usageRanges.push_back({
                .first = {caps.UsagePage, firstUsage},
                .last = {caps.UsagePage, lastUsage},
            });

            Types::Field field{};
            field.reportIndex = static_cast<std::uint32_t>(reportIndex);
            field.collection = caps.LinkCollection;
            field.usageOffset = static_cast<std::uint32_t>(usageOffset);
            field.usageCount = 1;
            field.bitOffsetKnown = false;
            field.bitSize = 1;
            field.reportCount = static_cast<std::uint32_t>(lastUsage - firstUsage) + 1U;
            field.logicalMaximum = 1;
            field.reportId = caps.ReportID;
            field.reportType = type;
            field.button = type == Types::ReportType::Input;
            field.rawFlags = fieldFlags(caps.BitField);
            field.flags = {
                (caps.BitField & 0x001U) != 0,
                (caps.BitField & 0x002U) != 0,
                (caps.BitField & 0x004U) != 0,
                (caps.BitField & 0x008U) != 0,
                (caps.BitField & 0x010U) != 0,
                (caps.BitField & 0x020U) != 0,
                (caps.BitField & 0x040U) != 0,
                (caps.BitField & 0x080U) != 0,
                false,
            };

            const std::uint32_t fieldIndex = static_cast<std::uint32_t>(descriptor.fields.size());
            descriptor.fields.push_back(field);
            reports[reportIndex].fields.push_back(fieldIndex);
            return true;
        }

        [[nodiscard]] bool appendNativeValueField(
            Types::Descriptor &descriptor,
            std::vector<NativeReportFields> &reports,
            Types::ReportType type,
            USHORT nativeReportBytes,
            const HIDP_VALUE_CAPS &caps)
        {
            const USAGE firstUsage = caps.IsRange ? caps.Range.UsageMin : caps.NotRange.Usage;
            const USAGE lastUsage = caps.IsRange ? caps.Range.UsageMax : firstUsage;
            if(lastUsage < firstUsage || caps.BitSize == 0 || caps.LinkCollection >= descriptor.collections.size() ||
               descriptor.fields.size() >= kMaximumNativeFields)
            {
                return false;
            }

            const std::size_t reportIndex = ensureNativeReport(reports, type, caps.ReportID, nativeReportBytes);
            const std::size_t usageOffset = descriptor.usageRanges.size();
            descriptor.usageRanges.push_back({
                .first = {caps.UsagePage, firstUsage},
                .last = {caps.UsagePage, lastUsage},
            });

            Types::Field field{};
            field.reportIndex = static_cast<std::uint32_t>(reportIndex);
            field.collection = caps.LinkCollection;
            field.usageOffset = static_cast<std::uint32_t>(usageOffset);
            field.usageCount = 1;
            field.bitOffsetKnown = false;
            field.bitSize = caps.BitSize;
            field.reportCount = caps.ReportCount;
            field.logicalMinimum = caps.LogicalMin;
            field.logicalMaximum = caps.LogicalMax;
            field.physicalMinimum = caps.PhysicalMin;
            field.physicalMaximum = caps.PhysicalMax;
            field.unitExponent = static_cast<std::int32_t>(caps.UnitsExp & 0x0FU);
            if(field.unitExponent >= 8)
            {
                field.unitExponent -= 16;
            }
            field.unit = caps.Units;
            field.reportId = caps.ReportID;
            field.reportType = type;
            field.rawFlags = fieldFlags(caps.BitField);
            field.flags = {
                (caps.BitField & 0x001U) != 0,
                (caps.BitField & 0x002U) != 0,
                (caps.BitField & 0x004U) != 0,
                (caps.BitField & 0x008U) != 0,
                (caps.BitField & 0x010U) != 0,
                (caps.BitField & 0x020U) != 0,
                caps.HasNull != FALSE,
                (caps.BitField & 0x080U) != 0,
                (caps.BitField & 0x100U) != 0,
            };

            const std::uint32_t fieldIndex = static_cast<std::uint32_t>(descriptor.fields.size());
            descriptor.fields.push_back(field);
            reports[reportIndex].fields.push_back(fieldIndex);
            return true;
        }

        [[nodiscard]] std::uint64_t readNativeBits(std::span<const std::byte> bytes, std::size_t bitOffset, std::uint32_t bitCount) noexcept
        {
            std::uint64_t value = 0;
            for(std::uint32_t bit = 0; bit < bitCount; ++bit)
            {
                const std::size_t sourceBit = bitOffset + bit;
                const std::uint8_t byte = std::to_integer<std::uint8_t>(bytes[sourceBit / 8U]);
                value |= (static_cast<std::uint64_t>(byte) >> (sourceBit % 8U) & 1U) << bit;
            }
            return value;
        }

        [[nodiscard]] std::uint64_t signExtendNativeValue(std::uint64_t value, std::uint32_t bitSize) noexcept
        {
            if(bitSize == 0 || bitSize >= 64)
            {
                return value;
            }

            const std::uint64_t signBit = std::uint64_t{1} << (bitSize - 1U);
            if((value & signBit) == 0)
            {
                return value;
            }
            return value | (~std::uint64_t{0} << bitSize);
        }

        [[nodiscard]] bool queryNativeCaps(
            PHIDP_PREPARSED_DATA preparsed,
            HIDP_REPORT_TYPE nativeType,
            USHORT buttonCount,
            USHORT valueCount,
            std::vector<HIDP_BUTTON_CAPS> &buttons,
            std::vector<HIDP_VALUE_CAPS> &values)
        {
            if(buttonCount > kMaximumNativeFields || valueCount > kMaximumNativeFields ||
               static_cast<std::size_t>(buttonCount) + valueCount > kMaximumNativeFields)
            {
                return false;
            }

            buttons.resize(buttonCount);
            values.resize(valueCount);
            if(!buttons.empty())
            {
                USHORT count = buttonCount;
                if(HidP_GetButtonCaps(nativeType, buttons.data(), &count, preparsed) != HIDP_STATUS_SUCCESS)
                {
                    return false;
                }
                buttons.resize(count);
            }
            if(!values.empty())
            {
                USHORT count = valueCount;
                if(HidP_GetValueCaps(nativeType, values.data(), &count, preparsed) != HIDP_STATUS_SUCCESS)
                {
                    return false;
                }
                values.resize(count);
            }
            return true;
        }

        [[nodiscard]] bool buildNativeCollections(PHIDP_PREPARSED_DATA preparsed, const HIDP_CAPS &capabilities, Types::Descriptor &descriptor)
        {
            if(capabilities.NumberLinkCollectionNodes == 0)
            {
                descriptor.collections.push_back({
                    .parent = UINT32_MAX,
                    .usage = {capabilities.UsagePage, capabilities.Usage},
                    .type = Types::CollectionType::Application,
                });
                return true;
            }
            if(capabilities.NumberLinkCollectionNodes > kMaximumNativeCollections)
            {
                return false;
            }

            std::vector<HIDP_LINK_COLLECTION_NODE> nativeCollections(capabilities.NumberLinkCollectionNodes);
            ULONG collectionCount = static_cast<ULONG>(nativeCollections.size());
            if(HidP_GetLinkCollectionNodes(nativeCollections.data(), &collectionCount, preparsed) != HIDP_STATUS_SUCCESS || collectionCount == 0 ||
               collectionCount > nativeCollections.size())
            {
                return false;
            }
            nativeCollections.resize(collectionCount);

            descriptor.collections.reserve(nativeCollections.size());
            for(std::size_t index = 0; index < nativeCollections.size(); ++index)
            {
                const HIDP_LINK_COLLECTION_NODE &native = nativeCollections[index];
                if((index == 0 && native.Parent != 0) || (index != 0 && native.Parent >= nativeCollections.size()))
                {
                    return false;
                }

                descriptor.collections.push_back({
                    .parent = index == 0 ? UINT32_MAX : native.Parent,
                    .usage = {native.LinkUsagePage, native.LinkUsage},
                    .type = static_cast<Types::CollectionType>(native.CollectionType),
                });
            }
            return true;
        }

        [[nodiscard]] bool buildNativeDescriptor(PHIDP_PREPARSED_DATA preparsed, const HIDP_CAPS &capabilities, Types::Descriptor &descriptor)
        {
            descriptor.source = Types::DescriptorSource::NativeCapabilities;
            descriptor.complete = false;
            if(!buildNativeCollections(preparsed, capabilities, descriptor))
            {
                return false;
            }

            struct ReportTypeCaps
            {
                Types::ReportType type;
                HIDP_REPORT_TYPE nativeType;
                USHORT nativeByteLength;
                USHORT buttonCount;
                USHORT valueCount;
            };
            const std::array<ReportTypeCaps, 3> reportTypes{{
                {Types::ReportType::Input,
                 HidP_Input,
                 capabilities.InputReportByteLength,
                 capabilities.NumberInputButtonCaps,
                 capabilities.NumberInputValueCaps},
                {Types::ReportType::Output,
                 HidP_Output,
                 capabilities.OutputReportByteLength,
                 capabilities.NumberOutputButtonCaps,
                 capabilities.NumberOutputValueCaps},
                {Types::ReportType::Feature,
                 HidP_Feature,
                 capabilities.FeatureReportByteLength,
                 capabilities.NumberFeatureButtonCaps,
                 capabilities.NumberFeatureValueCaps},
            }};

            std::vector<NativeReportFields> reports{};
            bool usesReportIds = false;
            for(const ReportTypeCaps &reportType : reportTypes)
            {
                std::vector<HIDP_BUTTON_CAPS> buttons{};
                std::vector<HIDP_VALUE_CAPS> values{};
                if(!queryNativeCaps(preparsed, reportType.nativeType, reportType.buttonCount, reportType.valueCount, buttons, values))
                {
                    return false;
                }

                for(const HIDP_BUTTON_CAPS &caps : buttons)
                {
                    usesReportIds = usesReportIds || caps.ReportID != 0;
                    if(!appendNativeButtonField(descriptor, reports, reportType.type, reportType.nativeByteLength, caps))
                    {
                        return false;
                    }
                }
                for(const HIDP_VALUE_CAPS &caps : values)
                {
                    usesReportIds = usesReportIds || caps.ReportID != 0;
                    if(!appendNativeValueField(descriptor, reports, reportType.type, reportType.nativeByteLength, caps))
                    {
                        return false;
                    }
                }

                if(reportType.nativeByteLength == 0)
                {
                    continue;
                }
                const bool typeHasReports = std::any_of(
                    reports.begin(),
                    reports.end(),
                    [&reportType](const NativeReportFields &report)
                    {
                        return report.layout.type == reportType.type;
                    });
                if(!typeHasReports && !usesReportIds)
                {
                    (void)ensureNativeReport(reports, reportType.type, 0, reportType.nativeByteLength);
                }
            }

            descriptor.usesReportIds = usesReportIds;
            descriptor.reports.reserve(reports.size());
            for(NativeReportFields &report : reports)
            {
                if(descriptor.reportFieldIndices.size() > std::numeric_limits<std::uint32_t>::max() - report.fields.size())
                {
                    return false;
                }
                report.layout.fieldIndexOffset = static_cast<std::uint32_t>(descriptor.reportFieldIndices.size());
                report.layout.fieldCount = static_cast<std::uint32_t>(report.fields.size());
                descriptor.reportFieldIndices.insert(descriptor.reportFieldIndices.end(), report.fields.begin(), report.fields.end());
                descriptor.reports.push_back(report.layout);
            }
            return true;
        }

        /// ------------------------------------------------------------
        /// Overlapped report transport
        /// ------------------------------------------------------------

        [[nodiscard]] bool waitForOperation(HANDLE device, OVERLAPPED &operation, DWORD timeout, DWORD &transferred, bool &timedOut) noexcept
        {
            timedOut = false;
            const DWORD wait = WaitForSingleObject(operation.hEvent, timeout);
            if(wait == WAIT_TIMEOUT)
            {
                timedOut = true;
                CancelIoEx(device, &operation);
                WaitForSingleObject(operation.hEvent, INFINITE);
            }
            else if(wait != WAIT_OBJECT_0)
            {
                const DWORD waitError = GetLastError();
                CancelIoEx(device, &operation);
                WaitForSingleObject(operation.hEvent, INFINITE);
                SetLastError(waitError);
                return false;
            }

            return GetOverlappedResult(device, &operation, &transferred, FALSE) != FALSE;
        }

        class Win32Connection final : public NativeConnection
        {
        public:
            Win32Connection(
                UniqueHandle device,
                bool usesReportIds,
                std::size_t nativeInputBytes,
                std::size_t normalizedInputBytes,
                std::size_t nativeOutputBytes,
                std::size_t nativeFeatureBytes,
                PHIDP_PREPARSED_DATA preparsedData,
                std::size_t maximumUsageCount,
                std::size_t maximumValueArrayBytes,
                bool decodeOnly = false)
                : device_(std::move(device))
                , inputEvent_(decodeOnly ? INVALID_HANDLE_VALUE : CreateEventW(nullptr, TRUE, FALSE, nullptr))
                , outputEvent_(decodeOnly ? INVALID_HANDLE_VALUE : CreateEventW(nullptr, TRUE, FALSE, nullptr))
                , usesReportIds_(usesReportIds)
                , nativeInputBuffer_(decodeOnly ? 0U : nativeInputBytes)
                , nativeOutputBuffer_(decodeOnly ? 0U : nativeOutputBytes)
                , nativeFeatureBuffer_(decodeOnly ? 0U : nativeFeatureBytes)
                , normalizedInputBytes_(normalizedInputBytes)
                , preparsedData_(preparsedData)
                , nativeDecodeBuffer_(nativeInputBytes)
                , usageScratch_(maximumUsageCount)
                , valueArrayScratch_(maximumValueArrayBytes)
                , decodeOnly_(decodeOnly)
            {
            }

            ~Win32Connection() override
            {
                (void)cancelPendingInput();
                if(preparsedData_ != nullptr)
                {
                    HidD_FreePreparsedData(preparsedData_);
                }
            }

            [[nodiscard]] bool ready() const noexcept
            {
                return device_.valid() && preparsedData_ != nullptr && (decodeOnly_ || (inputEvent_.valid() && outputEvent_.valid()));
            }

            // Input reports
            [[nodiscard]] SizeResult readInput(std::span<std::byte> destination, std::chrono::milliseconds timeout) noexcept override
            {
                if(decodeOnly_)
                {
                    return SizeResult::failure(failure(Code::Unsupported));
                }

                if(destination.size() < normalizedInputBytes_)
                {
                    return SizeResult::failure(failure(Code::DestinationTooSmall));
                }

                if(!hasBufferedInput_ && !inputPending_)
                {
                    if(!ResetEvent(inputEvent_.get()))
                    {
                        return SizeResult::failure(nativeFailure(Code::NativeFailure, "Resetting a Windows HID read event failed."));
                    }
                    inputOperation_ = {};
                    inputOperation_.hEvent = inputEvent_.get();
                    const BOOL started =
                        ReadFile(device_.get(), nativeInputBuffer_.data(), static_cast<DWORD>(nativeInputBuffer_.size()), nullptr, &inputOperation_);
                    if(!started && GetLastError() != ERROR_IO_PENDING)
                    {
                        return SizeResult::failure(nativeFailure(Code::ReadFailed, "Reading a Windows HID Input report failed."));
                    }
                    inputPending_ = true;
                }

                if(!hasBufferedInput_)
                {
                    const auto boundedTimeout = std::clamp<std::int64_t>(timeout.count(), 0, MAXDWORD - 1LL);
                    const DWORD wait = WaitForSingleObject(inputEvent_.get(), static_cast<DWORD>(boundedTimeout));
                    if(wait == WAIT_TIMEOUT)
                    {
                        return SizeResult::failure(failure(Code::TimedOut));
                    }
                    if(wait != WAIT_OBJECT_0)
                    {
                        const Status waitStatus = nativeFailure(Code::NativeFailure, "Waiting for a Windows HID Input report failed.");
                        (void)cancelPendingInput();
                        return SizeResult::failure(waitStatus);
                    }

                    DWORD transferred = 0;
                    if(!GetOverlappedResult(device_.get(), &inputOperation_, &transferred, FALSE))
                    {
                        inputPending_ = false;
                        return SizeResult::failure(nativeFailure(Code::ReadFailed, "Reading a Windows HID Input report failed."));
                    }
                    inputPending_ = false;
                    bufferedInputBytes_ = transferred;
                    hasBufferedInput_ = true;
                }

                if(bufferedInputBytes_ == 0 || bufferedInputBytes_ > nativeInputBuffer_.size())
                {
                    hasBufferedInput_ = false;
                    return SizeResult::failure(failure(Code::InvalidData, "Windows returned an invalid HID Input report length."));
                }

                const std::size_t prefixBytes = usesReportIds_ ? 0U : 1U;
                if(bufferedInputBytes_ < prefixBytes || (!usesReportIds_ && nativeInputBuffer_.front() != std::byte{0}))
                {
                    hasBufferedInput_ = false;
                    return SizeResult::failure(failure(Code::InvalidData, "The Windows HID report has an invalid report ID prefix."));
                }
                const std::size_t count = bufferedInputBytes_ - prefixBytes;
                if(count > destination.size())
                {
                    return SizeResult::failure(failure(Code::DestinationTooSmall));
                }
                std::copy_n(nativeInputBuffer_.begin() + static_cast<std::ptrdiff_t>(prefixBytes), count, destination.begin());
                hasBufferedInput_ = false;
                bufferedInputBytes_ = 0;
                return SizeResult::success(count);
            }

            [[nodiscard]] SizeResult decodeInputReport(
                const Types::Descriptor &descriptor,
                std::span<const std::byte> reportBytes,
                std::span<Types::DecodedInputValue> destination) noexcept override
            {
                if(preparsedData_ == nullptr)
                {
                    return SizeResult::failure(failure(Code::NotOpen));
                }

                const auto view = GameWIP::HID::reportView(descriptor, Types::ReportType::Input, reportBytes);
                if(!view.ok())
                {
                    return SizeResult::failure(view.status());
                }

                const Types::ReportLayout *layout = GameWIP::HID::findReport(descriptor, Types::ReportType::Input, view.value().reportId);
                if(layout == nullptr)
                {
                    return SizeResult::failure(failure(Code::NotFound));
                }

                std::size_t requiredValues = 0;
                if(layout->fieldIndexOffset > descriptor.reportFieldIndices.size() ||
                   layout->fieldCount > descriptor.reportFieldIndices.size() - layout->fieldIndexOffset)
                {
                    return SizeResult::failure(failure(Code::InvalidData, "The native HID report field range is invalid."));
                }
                const std::size_t fieldEnd = static_cast<std::size_t>(layout->fieldIndexOffset) + layout->fieldCount;
                for(std::size_t index = layout->fieldIndexOffset; index < fieldEnd; ++index)
                {
                    const std::uint32_t fieldIndex = descriptor.reportFieldIndices[index];
                    if(fieldIndex >= descriptor.fields.size())
                    {
                        return SizeResult::failure(failure(Code::InvalidData, "The native HID report refers to a missing field."));
                    }
                    const Types::Field &field = descriptor.fields[fieldIndex];
                    if(field.flags.constant || field.flags.bufferedBytes)
                    {
                        continue;
                    }
                    if(field.reportCount == 0 || field.reportCount > std::numeric_limits<std::size_t>::max() - requiredValues)
                    {
                        return SizeResult::failure(failure(Code::InvalidData, "A native HID field has an invalid value count."));
                    }
                    requiredValues += field.reportCount;
                }
                if(destination.size() < requiredValues)
                {
                    return SizeResult::failure(failure(Code::DestinationTooSmall, "The decoded-value destination is too small."));
                }

                // Restore Windows' leading zero report ID when the descriptor has no IDs.
                std::span<const std::byte> nativeReport = reportBytes;
                if(!usesReportIds_)
                {
                    if(reportBytes.size() >= nativeDecodeBuffer_.size())
                    {
                        return SizeResult::failure(failure(Code::SizeLimitExceeded, "The native HID report exceeds its transport buffer."));
                    }
                    nativeDecodeBuffer_.front() = std::byte{0};
                    std::copy(reportBytes.begin(), reportBytes.end(), nativeDecodeBuffer_.begin() + 1);
                    nativeReport = std::span<const std::byte>{nativeDecodeBuffer_}.first(reportBytes.size() + 1U);
                }
                if(nativeReport.size() > std::numeric_limits<ULONG>::max())
                {
                    return SizeResult::failure(failure(Code::SizeLimitExceeded));
                }

                const auto nativeFailureStatus = [](NTSTATUS nativeStatus, std::string_view message)
                {
                    return Status::withDiagnostic(
                        Code::NativeFailure,
                        GameWIP::Status::Types::NativeCode{
                            .domain = GameWIP::Status::Types::NativeCodeDomain::NtStatus,
                            .value = static_cast<std::int64_t>(nativeStatus),
                        },
                        message);
                };

                std::size_t outputIndex = 0;
                for(std::size_t index = layout->fieldIndexOffset; index < fieldEnd; ++index)
                {
                    const std::uint32_t fieldIndex = descriptor.reportFieldIndices[index];
                    const Types::Field &field = descriptor.fields[fieldIndex];
                    if(field.flags.constant || field.flags.bufferedBytes)
                    {
                        continue;
                    }

                    const std::optional<Types::Usage> firstUsage = GameWIP::HID::usageAt(descriptor, field, 0);
                    if(!firstUsage.has_value())
                    {
                        return SizeResult::failure(failure(Code::InvalidData, "A native HID field has no usable usage."));
                    }

                    if(field.button)
                    {
                        if(usageScratch_.empty())
                        {
                            return SizeResult::failure(failure(Code::SizeLimitExceeded, "The native HID usage buffer is empty."));
                        }

                        ULONG usageLength = static_cast<ULONG>(usageScratch_.size());
                        const NTSTATUS usageStatus = HidP_GetUsages(
                            HidP_Input,
                            firstUsage->page,
                            static_cast<USHORT>(field.collection),
                            usageScratch_.data(),
                            &usageLength,
                            preparsedData_,
                            reinterpret_cast<PCHAR>(const_cast<std::byte *>(nativeReport.data())),
                            static_cast<ULONG>(nativeReport.size()));
                        if(usageStatus != HIDP_STATUS_SUCCESS && usageStatus != HIDP_STATUS_BUTTON_NOT_PRESSED)
                        {
                            return SizeResult::failure(nativeFailureStatus(usageStatus, "Decoding native HID button values failed."));
                        }

                        for(std::uint32_t valueIndex = 0; valueIndex < field.reportCount; ++valueIndex)
                        {
                            const std::optional<Types::Usage> usage = GameWIP::HID::usageAt(descriptor, field, valueIndex);
                            if(!usage.has_value())
                            {
                                return SizeResult::failure(failure(Code::InvalidData, "A native HID button usage range is incomplete."));
                            }
                            const bool pressed = std::find(usageScratch_.begin(), usageScratch_.begin() + usageLength, usage->id) !=
                                                 usageScratch_.begin() + usageLength;
                            destination[outputIndex++] = {
                                .fieldIndex = fieldIndex,
                                .valueIndex = valueIndex,
                                .rawValue = pressed ? 1U : 0U,
                                .kind = Types::InputValueKind::Boolean,
                            };
                        }
                        continue;
                    }

                    if(!field.flags.variable && field.reportCount > 1)
                    {
                        if(field.bitSize == 0 || field.bitSize > 64)
                        {
                            return SizeResult::failure(failure(Code::Unsupported, "The native HID value array exceeds the scalar decoder width."));
                        }
                        const std::uint64_t totalBits = static_cast<std::uint64_t>(field.bitSize) * field.reportCount;
                        const std::size_t byteCount = static_cast<std::size_t>(totalBits / 8U + (totalBits % 8U != 0 ? 1U : 0U));
                        if(byteCount > valueArrayScratch_.size() || byteCount > std::numeric_limits<USHORT>::max())
                        {
                            return SizeResult::failure(failure(Code::SizeLimitExceeded, "The native HID value array exceeds its reusable buffer."));
                        }

                        std::fill_n(valueArrayScratch_.begin(), byteCount, std::byte{0});
                        const NTSTATUS arrayStatus = HidP_GetUsageValueArray(
                            HidP_Input,
                            firstUsage->page,
                            static_cast<USHORT>(field.collection),
                            firstUsage->id,
                            reinterpret_cast<PCHAR>(valueArrayScratch_.data()),
                            static_cast<USHORT>(byteCount),
                            preparsedData_,
                            reinterpret_cast<PCHAR>(const_cast<std::byte *>(nativeReport.data())),
                            static_cast<ULONG>(nativeReport.size()));
                        if(arrayStatus != HIDP_STATUS_SUCCESS)
                        {
                            return SizeResult::failure(nativeFailureStatus(arrayStatus, "Decoding a native HID value array failed."));
                        }

                        std::span<const std::byte> values{valueArrayScratch_};
                        values = values.first(byteCount);
                        for(std::uint32_t valueIndex = 0; valueIndex < field.reportCount; ++valueIndex)
                        {
                            std::uint64_t rawValue = readNativeBits(values, static_cast<std::size_t>(valueIndex) * field.bitSize, field.bitSize);
                            const bool signedValue = field.logicalMinimum < 0;
                            if(signedValue)
                            {
                                rawValue = signExtendNativeValue(rawValue, field.bitSize);
                            }
                            destination[outputIndex++] = {
                                .fieldIndex = fieldIndex,
                                .valueIndex = valueIndex,
                                .rawValue = rawValue,
                                .kind = signedValue ? Types::InputValueKind::SignedInteger : Types::InputValueKind::UnsignedInteger,
                            };
                        }
                        continue;
                    }

                    if(field.bitSize == 0 || field.bitSize > 32)
                    {
                        return SizeResult::failure(failure(Code::Unsupported, "The native HID scalar exceeds the Win32 HID API width."));
                    }
                    for(std::uint32_t valueIndex = 0; valueIndex < field.reportCount; ++valueIndex)
                    {
                        const std::optional<Types::Usage> usage = GameWIP::HID::usageAt(descriptor, field, valueIndex);
                        if(!usage.has_value())
                        {
                            return SizeResult::failure(failure(Code::InvalidData, "A native HID value usage range is incomplete."));
                        }

                        ULONG rawValue = 0;
                        const NTSTATUS valueStatus = HidP_GetUsageValue(
                            HidP_Input,
                            usage->page,
                            static_cast<USHORT>(field.collection),
                            usage->id,
                            &rawValue,
                            preparsedData_,
                            reinterpret_cast<PCHAR>(const_cast<std::byte *>(nativeReport.data())),
                            static_cast<ULONG>(nativeReport.size()));
                        if(valueStatus == HIDP_STATUS_NULL && field.flags.nullState)
                        {
                            destination[outputIndex++] = {
                                .fieldIndex = fieldIndex,
                                .valueIndex = valueIndex,
                                .rawValue = 0,
                                .kind = Types::InputValueKind::Null,
                            };
                            continue;
                        }
                        if(valueStatus != HIDP_STATUS_SUCCESS)
                        {
                            return SizeResult::failure(nativeFailureStatus(valueStatus, "Decoding a native HID scalar failed."));
                        }

                        const bool signedValue = field.logicalMinimum < 0;
                        const std::uint64_t value = signedValue ? signExtendNativeValue(rawValue, field.bitSize) : rawValue;
                        const bool boolean = field.bitSize == 1 && field.logicalMinimum == 0 && field.logicalMaximum == 1;
                        destination[outputIndex++] = {
                            .fieldIndex = fieldIndex,
                            .valueIndex = valueIndex,
                            .rawValue = value,
                            .kind = signedValue ? Types::InputValueKind::SignedInteger
                                                : (boolean ? Types::InputValueKind::Boolean : Types::InputValueKind::UnsignedInteger),
                        };
                    }
                }
                return SizeResult::success(outputIndex);
            }

            // Output reports
            [[nodiscard]] Status writeOutput(std::span<const std::byte> report) noexcept override
            {
                if(decodeOnly_)
                {
                    return failure(Code::Unsupported);
                }

                if(report.size() > nativeOutputBuffer_.size())
                {
                    return failure(Code::SizeLimitExceeded);
                }

                std::span<const std::byte> request = report;
                if(!usesReportIds_)
                {
                    if(report.size() + 1U > nativeOutputBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    nativeOutputBuffer_.front() = std::byte{0};
                    std::copy(report.begin(), report.end(), nativeOutputBuffer_.begin() + 1);
                    request = std::span<const std::byte>(nativeOutputBuffer_).first(report.size() + 1U);
                }

                const Status inputStatus = cancelPendingInput();
                if(!inputStatus.ok())
                {
                    return inputStatus;
                }

                if(!ResetEvent(outputEvent_.get()))
                {
                    return nativeFailure(Code::NativeFailure, "Resetting a Windows HID write event failed.");
                }
                OVERLAPPED operation{};
                operation.hEvent = outputEvent_.get();
                DWORD transferred = 0;
                const BOOL started =
                    WriteFile(device_.get(), const_cast<std::byte *>(request.data()), static_cast<DWORD>(request.size()), nullptr, &operation);
                if(!started && GetLastError() != ERROR_IO_PENDING)
                {
                    return nativeFailure(Code::WriteFailed, "Writing a Windows HID Output report failed.");
                }

                bool timedOut = false;
                if(!waitForOperation(device_.get(), operation, INFINITE, transferred, timedOut))
                {
                    return nativeFailure(Code::WriteFailed, "Writing a Windows HID Output report failed.");
                }
                return transferred == request.size() ? Status{} : failure(Code::PartialWrite);
            }

            // Feature reports
            [[nodiscard]] Status getFeature(std::span<std::byte> report) noexcept override
            {
                if(decodeOnly_)
                {
                    return failure(Code::Unsupported);
                }

                if(report.empty())
                {
                    return failure(Code::InvalidArgument);
                }

                if(report.size() > nativeFeatureBuffer_.size())
                {
                    return failure(Code::SizeLimitExceeded);
                }

                std::span<std::byte> request = nativeFeatureBuffer_;
                if(!usesReportIds_)
                {
                    if(report.size() + 1U > nativeFeatureBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    nativeFeatureBuffer_.front() = std::byte{0};
                    request = std::span<std::byte>(nativeFeatureBuffer_).first(report.size() + 1U);
                }
                else if(std::to_integer<std::uint8_t>(report.front()) == 0)
                {
                    return failure(Code::InvalidData, "A numbered Feature report requires a nonzero report ID.");
                }
                else
                {
                    std::copy(report.begin(), report.end(), nativeFeatureBuffer_.begin());
                    request = std::span<std::byte>(nativeFeatureBuffer_).first(report.size());
                }

                const Status inputStatus = cancelPendingInput();
                if(!inputStatus.ok())
                {
                    return inputStatus;
                }

                if(!HidD_GetFeature(device_.get(), request.data(), static_cast<ULONG>(request.size())))
                {
                    return nativeFailure(Code::ReadFailed, "Reading a Windows HID Feature report failed.");
                }
                const std::size_t prefixBytes = usesReportIds_ ? 0U : 1U;
                std::copy(
                    nativeFeatureBuffer_.begin() + static_cast<std::ptrdiff_t>(prefixBytes),
                    nativeFeatureBuffer_.begin() + static_cast<std::ptrdiff_t>(prefixBytes + report.size()),
                    report.begin());
                return {};
            }

            [[nodiscard]] Status setFeature(std::span<const std::byte> report) noexcept override
            {
                if(decodeOnly_)
                {
                    return failure(Code::Unsupported);
                }
                if(report.empty())
                {
                    return failure(Code::InvalidArgument);
                }
                if(report.size() > nativeFeatureBuffer_.size())
                {
                    return failure(Code::SizeLimitExceeded);
                }

                std::span<const std::byte> request = nativeFeatureBuffer_;
                if(!usesReportIds_)
                {
                    if(report.size() + 1U > nativeFeatureBuffer_.size())
                    {
                        return failure(Code::SizeLimitExceeded);
                    }
                    nativeFeatureBuffer_.front() = std::byte{0};
                    std::copy(report.begin(), report.end(), nativeFeatureBuffer_.begin() + 1);
                    request = std::span<const std::byte>(nativeFeatureBuffer_).first(report.size() + 1U);
                }
                else if(std::to_integer<std::uint8_t>(report.front()) == 0)
                {
                    return failure(Code::InvalidData, "A numbered Feature report requires a nonzero report ID.");
                }
                else
                {
                    std::copy(report.begin(), report.end(), nativeFeatureBuffer_.begin());
                    request = std::span<const std::byte>(nativeFeatureBuffer_).first(report.size());
                }

                const Status inputStatus = cancelPendingInput();
                if(!inputStatus.ok())
                {
                    return inputStatus;
                }
                if(!HidD_SetFeature(device_.get(), const_cast<std::byte *>(request.data()), static_cast<ULONG>(request.size())))
                {
                    return nativeFailure(Code::WriteFailed, "Writing a Windows HID Feature report failed.");
                }
                return {};
            }

        private:
            [[nodiscard]] Status cancelPendingInput() noexcept
            {
                if(!inputPending_)
                {
                    return {};
                }

                if(!CancelIoEx(device_.get(), &inputOperation_) && GetLastError() != ERROR_NOT_FOUND)
                {
                    return nativeFailure(Code::NativeFailure, "Canceling a Windows HID Input read failed.");
                }

                if(WaitForSingleObject(inputEvent_.get(), INFINITE) != WAIT_OBJECT_0)
                {
                    return nativeFailure(Code::NativeFailure, "Waiting for a canceled Windows HID Input read failed.");
                }

                DWORD transferred = 0;
                if(GetOverlappedResult(device_.get(), &inputOperation_, &transferred, FALSE))
                {
                    bufferedInputBytes_ = transferred;
                    hasBufferedInput_ = true;
                }
                else if(GetLastError() != ERROR_OPERATION_ABORTED)
                {
                    inputPending_ = false;
                    return nativeFailure(Code::ReadFailed, "Completing a canceled Windows HID Input read failed.");
                }

                inputPending_ = false;
                return {};
            }

            UniqueHandle device_{};
            UniqueHandle inputEvent_{};
            UniqueHandle outputEvent_{};
            OVERLAPPED inputOperation_{};
            bool usesReportIds_ = false;
            std::vector<std::byte> nativeInputBuffer_{};
            std::vector<std::byte> nativeOutputBuffer_{};
            std::vector<std::byte> nativeFeatureBuffer_{};
            std::size_t normalizedInputBytes_ = 0;
            PHIDP_PREPARSED_DATA preparsedData_ = nullptr;
            std::vector<std::byte> nativeDecodeBuffer_{};
            std::vector<USAGE> usageScratch_{};
            std::vector<std::byte> valueArrayScratch_{};
            DWORD bufferedInputBytes_ = 0;
            bool inputPending_ = false;
            bool hasBufferedInput_ = false;
            bool decodeOnly_ = false;
        };

        /// ------------------------------------------------------------
        /// Device metadata and enumeration helpers
        /// ------------------------------------------------------------

        [[nodiscard]] Types::DeviceInfo deviceInfo(HANDLE device, std::wstring_view path, bool accessible)
        {
            Types::DeviceInfo info{};
            info.path = toUtf8(path);
            info.accessible = accessible;

            if(accessible)
            {
                info.name = hidString(device, HidD_GetProductString);
                info.manufacturer = hidString(device, HidD_GetManufacturerString);
                info.serialNumber = hidString(device, HidD_GetSerialNumberString);

                HIDD_ATTRIBUTES attributes{};
                attributes.Size = sizeof(attributes);
                if(HidD_GetAttributes(device, &attributes))
                {
                    info.vendorId = attributes.VendorID;
                    info.productId = attributes.ProductID;
                    info.version = attributes.VersionNumber;
                }

                PreparsedData preparsed{};
                HIDP_CAPS capabilities{};
                if(queryCapabilities(device, preparsed, capabilities))
                {
                    info.usagePage = capabilities.UsagePage;
                    info.usage = capabilities.Usage;
                }
            }
            return info;
        }

        [[nodiscard]] bool queryInterfacePath(HDEVINFO set, SP_DEVICE_INTERFACE_DATA &interfaceData, std::wstring &path)
        {
            DWORD requiredBytes = 0;
            SetupDiGetDeviceInterfaceDetailW(set, &interfaceData, nullptr, 0, &requiredBytes, nullptr);
            if(requiredBytes < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
            {
                return false;
            }

            const std::size_t detailCount =
                (requiredBytes + sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) - 1U) / sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            std::unique_ptr<SP_DEVICE_INTERFACE_DETAIL_DATA_W[]> storage = std::make_unique<SP_DEVICE_INTERFACE_DETAIL_DATA_W[]>(detailCount);
            SP_DEVICE_INTERFACE_DETAIL_DATA_W *detail = storage.get();
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            if(!SetupDiGetDeviceInterfaceDetailW(set, &interfaceData, detail, requiredBytes, nullptr, nullptr))
            {
                return false;
            }
            path = detail->DevicePath;
            return true;
        }

    } // namespace

    /// ------------------------------------------------------------
    /// Device discovery
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<std::vector<Types::DeviceInfo>> enumerateDevices() noexcept
    {
        try
        {
            GUID hidClass{};
            HidD_GetHidGuid(&hidClass);
            HDEVINFO devices = SetupDiGetClassDevsW(&hidClass, nullptr, nullptr, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
            if(devices == INVALID_HANDLE_VALUE)
            {
                return InfoResult::failure(nativeFailure(Code::DirectoryListFailed, "Enumerating Windows HID interfaces failed."));
            }

            struct DeviceInfoSetGuard
            {
                HDEVINFO value;
                ~DeviceInfoSetGuard()
                {
                    if(value != INVALID_HANDLE_VALUE)
                    {
                        SetupDiDestroyDeviceInfoList(value);
                    }
                }
            } guard{devices};

            std::vector<Types::DeviceInfo> result{};
            for(DWORD index = 0;; ++index)
            {
                SP_DEVICE_INTERFACE_DATA interfaceData{};
                interfaceData.cbSize = sizeof(interfaceData);
                if(!SetupDiEnumDeviceInterfaces(devices, nullptr, &hidClass, index, &interfaceData))
                {
                    if(GetLastError() == ERROR_NO_MORE_ITEMS)
                    {
                        break;
                    }
                    return InfoResult::failure(nativeFailure(Code::DirectoryListFailed, "Enumerating Windows HID interfaces failed."));
                }

                std::wstring path{};
                if(!queryInterfacePath(devices, interfaceData, path))
                {
                    continue;
                }

                UniqueHandle device(openHidHandle(path, 0));
                result.push_back(deviceInfo(device.get(), path, device.valid()));
            }
            return InfoResult::success(std::move(result));
        }
        catch(const std::bad_alloc &)
        {
            return InfoResult::failure(failure(Code::OutOfMemory));
        }
        catch(...)
        {
            return InfoResult::failure(failure(Code::Unknown, "Windows HID interfaces could not be enumerated."));
        }
    }

    /// ------------------------------------------------------------
    /// Device opening
    /// ------------------------------------------------------------

    namespace
    {
        [[nodiscard]] GameWIP::Status::Types::Result<OpenedDevice> openDeviceWithAccess(
            std::string_view path,
            std::size_t maximumFeatureReportBytes,
            DWORD access,
            bool decodeOnly) noexcept
        {
            if(path.empty() || path.contains('\0'))
            {
                return OpenResult::failure(failure(Code::InvalidArgument, "The Windows HID interface path is invalid."));
            }

            try
            {
                const auto measured = GameWIP::Unicode::Utf8::measureToUtf16(path);
                if(measured.outcome != GameWIP::Unicode::Types::MeasureOutcome::Measured || measured.sourceBytesProcessed != path.size())
                {
                    return OpenResult::failure(failure(Code::InvalidArgument, "The Windows HID path is not valid UTF-8."));
                }

                std::vector<char16_t> utf16(measured.requiredCodeUnits);
                const auto converted = GameWIP::Unicode::Utf8::convertToUtf16(path, utf16);
                if(converted.outcome != GameWIP::Unicode::Types::ConversionOutcome::Converted || converted.sourceBytesConsumed != path.size())
                {
                    return OpenResult::failure(failure(Code::InvalidArgument, "The Windows HID path is not valid UTF-8."));
                }

                std::wstring widePath(utf16.size(), L'\0');
                std::transform(
                    utf16.begin(),
                    utf16.end(),
                    widePath.begin(),
                    [](char16_t codeUnit)
                    {
                        return static_cast<wchar_t>(codeUnit);
                    });

                UniqueHandle device(openHidHandle(widePath, access));
                if(!device.valid())
                {
                    return OpenResult::failure(nativeFailure(Code::OpenFailed, "Opening the Windows HID interface failed."));
                }

                PreparsedData preparsed{};
                HIDP_CAPS capabilities{};
                if(!queryCapabilities(device.get(), preparsed, capabilities))
                {
                    return OpenResult::failure(failure(Code::InvalidData, "Windows could not read the HID capability descriptor."));
                }
                OpenedDevice opened{};
                if(!decodeOnly)
                {
                    opened.info = deviceInfo(device.get(), widePath, true);
                }
                if(!buildNativeDescriptor(preparsed.get(), capabilities, opened.descriptor))
                {
                    return OpenResult::failure(failure(Code::SizeLimitExceeded, "Windows HID capabilities exceed the supported descriptor limits."));
                }

                const std::size_t nativeInputBytes = capabilities.InputReportByteLength;
                const std::size_t prefixBytes = 1U;
                const std::size_t normalizedInputBytes =
                    opened.descriptor.usesReportIds ? nativeInputBytes : (nativeInputBytes >= prefixBytes ? nativeInputBytes - prefixBytes : 0);
                const bool hasInputReports = std::any_of(
                    opened.descriptor.reports.begin(),
                    opened.descriptor.reports.end(),
                    [](const Types::ReportLayout &report)
                    {
                        return report.type == Types::ReportType::Input;
                    });
                if(hasInputReports && normalizedInputBytes == 0)
                {
                    return OpenResult::failure(failure(Code::InvalidData, "The HID Input report has no payload bytes."));
                }

                const std::size_t nativeFeatureBytes = std::min<std::size_t>(capabilities.FeatureReportByteLength, maximumFeatureReportBytes + 1U);
                const std::size_t maximumUsageCount = static_cast<std::size_t>(HidP_MaxUsageListLength(HidP_Input, 0, preparsed.get()));
                const bool hasButtonFields = std::any_of(
                    opened.descriptor.fields.begin(),
                    opened.descriptor.fields.end(),
                    [](const Types::Field &field)
                    {
                        return field.reportType == Types::ReportType::Input && field.button;
                    });
                if(hasButtonFields && maximumUsageCount == 0)
                {
                    return OpenResult::failure(failure(Code::InvalidData, "Windows could not determine the HID button usage limit."));
                }

                std::size_t maximumValueArrayBytes = 0;
                for(const Types::Field &field : opened.descriptor.fields)
                {
                    if(field.reportType != Types::ReportType::Input || field.flags.constant || field.flags.bufferedBytes || field.flags.variable ||
                       field.reportCount <= 1 || field.bitSize == 0)
                    {
                        continue;
                    }
                    const std::uint64_t totalBits = static_cast<std::uint64_t>(field.bitSize) * field.reportCount;
                    const std::uint64_t arrayBytes = totalBits / 8U + (totalBits % 8U != 0 ? 1U : 0U);
                    if(arrayBytes <= std::numeric_limits<USHORT>::max())
                    {
                        maximumValueArrayBytes = std::max(maximumValueArrayBytes, static_cast<std::size_t>(arrayBytes));
                    }
                }
                auto connection = std::make_unique<Win32Connection>(
                    std::move(device),
                    opened.descriptor.usesReportIds,
                    nativeInputBytes,
                    normalizedInputBytes,
                    capabilities.OutputReportByteLength,
                    nativeFeatureBytes,
                    preparsed.get(),
                    maximumUsageCount,
                    maximumValueArrayBytes,
                    decodeOnly);
                static_cast<void>(preparsed.release());
                if(!connection->ready())
                {
                    return OpenResult::failure(nativeFailure(Code::NativeFailure, "Creating a Windows HID transport event failed."));
                }
                opened.connection = std::move(connection);
                return OpenResult::success(std::move(opened));
            }
            catch(const std::bad_alloc &)
            {
                return OpenResult::failure(failure(Code::OutOfMemory));
            }
            catch(...)
            {
                return OpenResult::failure(failure(Code::Unknown, "The Windows HID interface could not be opened."));
            }
        }
    } // namespace

    GameWIP::Status::Types::Result<OpenedDevice> openDevice(std::string_view path, std::size_t maximumFeatureReportBytes) noexcept
    {
        return openDeviceWithAccess(path, maximumFeatureReportBytes, GENERIC_READ | GENERIC_WRITE, false);
    }

    [[nodiscard]] static GameWIP::Status::Types::Result<OpenedDevice> openRawInputDecoder(std::string_view path) noexcept
    {
        return openDeviceWithAccess(path, 0, 0, true);
    }
} // namespace GameWIP::HID::Platform

namespace GameWIP::HID::Platform::Win32::Internal
{
    struct RawInputDecoder::Impl
    {
        GameWIP::HID::Platform::OpenedDevice opened{};
    };

    RawInputDecoder::RawInputDecoder() noexcept = default;
    RawInputDecoder::~RawInputDecoder() = default;
    RawInputDecoder::RawInputDecoder(RawInputDecoder &&) noexcept = default;
    RawInputDecoder &RawInputDecoder::operator=(RawInputDecoder &&) noexcept = default;

    GameWIP::Status::Types::Result<void> RawInputDecoder::open(const Types::DeviceInfo &device) noexcept
    {
        close();
        if(device.path.empty())
        {
            return GameWIP::Status::Types::Result<void>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::InvalidArgument));
        }

        auto opened = GameWIP::HID::Platform::openRawInputDecoder(device.path);
        if(!opened.ok())
        {
            return GameWIP::Status::Types::Result<void>::failure(opened.status());
        }

        try
        {
            auto state = std::make_unique<Impl>();
            state->opened = std::move(opened.value());
            impl_ = std::move(state);
            return GameWIP::Status::Types::Result<void>::success();
        }
        catch(const std::bad_alloc &)
        {
            return GameWIP::Status::Types::Result<void>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }
    }

    void RawInputDecoder::close() noexcept
    {
        impl_.reset();
    }

    bool RawInputDecoder::isOpen() const noexcept
    {
        return impl_ != nullptr && impl_->opened.connection != nullptr;
    }

    const Types::Descriptor *RawInputDecoder::descriptor() const noexcept
    {
        return isOpen() ? &impl_->opened.descriptor : nullptr;
    }

    GameWIP::Status::Types::Result<std::size_t> RawInputDecoder::maximumDecodedInputValues() const noexcept
    {
        if(!isOpen())
        {
            return GameWIP::Status::Types::Result<std::size_t>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::NotOpen));
        }
        return GameWIP::HID::maximumDecodedInputValues(impl_->opened.descriptor);
    }

    GameWIP::Status::Types::Result<std::size_t> RawInputDecoder::decodeInputReport(
        std::span<const std::byte> report,
        std::span<Types::DecodedInputValue> destination) noexcept
    {
        if(!isOpen())
        {
            return GameWIP::Status::Types::Result<std::size_t>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::NotOpen));
        }

        const Types::Descriptor &descriptor = impl_->opened.descriptor;
        if(!descriptor.usesReportIds)
        {
            // Windows Raw Input includes a zero report-ID byte for unnumbered reports.
            if(report.empty() || report.front() != std::byte{0})
            {
                return GameWIP::Status::Types::Result<std::size_t>::failure(
                    GameWIP::Status::Types::Status::withDiagnostic(
                        GameWIP::Status::Types::Code::InvalidData,
                        "The unnumbered Raw Input HID report has an invalid report ID prefix."));
            }
            report = report.subspan(1);
        }

        return impl_->opened.connection->decodeInputReport(descriptor, report, destination);
    }
} // namespace GameWIP::HID::Platform::Win32::Internal
