/// @file reports.cpp
/// @brief Retains bounded raw input reports for frames and decoders.

#include "input/internal/backend_writer.h"
#include "input/internal/system_state.h"

#include <algorithm>
#include <cstddef>
#include <new>
#include <string>
#include <string_view>
#include <utility>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Code;

        [[nodiscard]] Types::Timestamp receivedTimestamp() noexcept
        {
            return {.receivedAt = Types::Clock::now()};
        }
    } // namespace

    bool BackendWriter::capturesRawReports() const noexcept
    {
        return state_ != nullptr && state_->open && state_->configuration.captureRawReports;
    }

    bool BackendWriter::capturesParsedHidFields() const noexcept
    {
        return capturesRawReports() && state_->captureParsedHidFields;
    }

    void BackendWriter::appendRawReport(
        Types::DeviceId device,
        Types::BackendKind backend,
        std::string_view sourcePersistentKey,
        std::span<const std::byte> bytes,
        std::span<const Types::HidFieldValue> fields) noexcept
    {
        if(!capturesRawReports())
        {
            return;
        }

        const Types::Configuration &configuration = state_->configuration;
        if(state_->pendingRawReports.size() >= configuration.rawReportCapacity)
        {
            state_->pendingDiscontinuity = true;
            return;
        }

        const std::size_t byteCount = std::min(bytes.size(), configuration.maximumRawReportBytes);
        const std::size_t fieldOffset = state_->pendingHidFields.size();
        const std::size_t fieldCapacity = state_->captureParsedHidFields && configuration.maximumRawReportFields > fieldOffset
                                              ? configuration.maximumRawReportFields - fieldOffset
                                              : 0;
        const std::size_t fieldCount = std::min(fields.size(), fieldCapacity);
        const std::size_t initialFieldCount = state_->pendingHidFields.size();
        bool reportAdded = false;

        try
        {
            Types::RawReport report{
                .device = state_->resolveDeviceId(device),
                .backend = backend,
                .sourcePersistentKey = std::string{sourcePersistentKey},
                .timestamp = receivedTimestamp(),
            };
            report.bytes.assign(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(byteCount));
            state_->pendingRawReports.push_back(std::move(report));
            reportAdded = true;
            state_->pendingHidFields.insert(state_->pendingHidFields.end(), fields.begin(), fields.begin() + static_cast<std::ptrdiff_t>(fieldCount));
            state_->pendingRawReportFieldRanges.push_back({fieldOffset, fieldCount});

            const bool bytesTruncated = byteCount != bytes.size();
            const bool fieldsTruncated = state_->captureParsedHidFields && fieldCount != fields.size();
            if(bytesTruncated || fieldsTruncated)
            {
                const std::string_view reason = bytesTruncated && fieldsTruncated
                                                    ? "Raw report bytes and parsed HID fields exceeded their capture limits."
                                                : bytesTruncated ? "Raw report bytes exceeded the configured capture limit."
                                                                 : "Parsed HID fields exceeded their configured capture limit.";
                state_->recordInvalidReport(Code::SizeLimitExceeded, reason, backend, device);
            }
        }
        catch(const std::bad_alloc &)
        {
            if(reportAdded)
            {
                state_->pendingRawReports.pop_back();
            }
            state_->pendingHidFields.resize(initialFieldCount);
            state_->pendingDiscontinuity = true;
        }
    }
} // namespace GameWIP::Input::Internal
