/// @file input_lifecycle.cpp
/// @brief Captures Input health and closes the runtime Input session.

#include "runtime/diagnostics/runtime_diagnostics.h"

#include "runtime/diagnostics/input/event_format.h"
#include "logger/logging.h"

#include <cstdint>

namespace
{
    namespace Logger = GameWIP::Logger;
    using LogArea = GameWIP::Game::Logging::Area;

    [[nodiscard]] bool expectedHidProbeFailure(const GameWIP::Input::Types::BackendFailureInfo &failure) noexcept
    {
        using Code = GameWIP::Status::Types::Code;
        return failure.backend == GameWIP::Input::Types::BackendKind::Win32Hid &&
               (!failure.device.has_value() || !failure.device->isValid()) &&
               (failure.status.code() == Code::PermissionDenied || failure.status.code() == Code::OpenFailed ||
                failure.status.code() == Code::Unsupported);
    }

    [[nodiscard]] std::string_view decoderFailureStage(GameWIP::Input::Types::DecoderFailureStage stage) noexcept
    {
        using Stage = GameWIP::Input::Types::DecoderFailureStage;
        switch(stage)
        {
        case Stage::Start:
            return "start";
        case Stage::ProcessBatch:
            return "process_batch";
        case Stage::Writer:
            return "writer";
        }
        return "unknown";
    }

    [[nodiscard]] std::string_view nativeCodeDomain(GameWIP::Status::Types::NativeCodeDomain domain) noexcept
    {
        using Domain = GameWIP::Status::Types::NativeCodeDomain;
        switch(domain)
        {
        case Domain::Win32Error:
            return "win32_error";
        case Domain::HResult:
            return "hresult";
        case Domain::NtStatus:
            return "ntstatus";
        case Domain::Errno:
            return "errno";
        case Domain::Winsock:
            return "winsock";
        case Domain::Other:
            return "other";
        }
        return "unknown";
    }

    void addStatusDetails(Logger::Record &record, const GameWIP::Status::Types::Status &status)
    {
        const GameWIP::Status::Types::Diagnostic *diagnostic = status.diagnostic();
        if(diagnostic == nullptr)
        {
            return;
        }

        if(!diagnostic->message.empty())
        {
            record.field("status_detail", diagnostic->message);
        }
        if(diagnostic->nativeCode.has_value())
        {
            record.field("native_code_domain", nativeCodeDomain(diagnostic->nativeCode->domain)).field("native_code", diagnostic->nativeCode->value);
        }
    }
} // namespace

namespace GameWIP::Game::RuntimeDiagnostics
{
    void reportInputSystemHealth(const Input::System &input)
    {
        // Capture health before Manager detaches and closes the shared Input session.
        const auto healthStatus = input.health();
        if(healthStatus.ok())
        {
            const GameWIP::Input::Types::Health &health = healthStatus.value();
            if(Logger::shouldLog(Logger::Types::Level::Trace, LogArea::Input))
            {
                Logger::trace(
                    LogArea::Input,
                    Logger::record()
                        .field("active_device_count", health.activeDeviceCount)
                        .field("dropped_events", health.totalDroppedEvents)
                        .field("dropped_observations", health.totalDroppedObservations)
                        .field("invalid_reports", health.totalInvalidReports)
                        .field("invalid_report_details_omitted", health.totalInvalidReportDetailsOmitted)
                        .field("backend_failures", health.totalBackendFailures)
                        .field("backend_failure_details_omitted", health.totalBackendFailureDetailsOmitted)
                        .field("decoder_failures", health.totalDecoderFailures),
                    "Input session health");
            }
            // Report one warning per distinct invalid-report reason.
            const auto invalidReportResult = input.invalidReportFailures();
            if(invalidReportResult.ok())
            {
                for(const GameWIP::Input::Types::InvalidReportFailureInfo &failure : invalidReportResult.value())
                {
                    Logger::Record record = Logger::record();
                    record.field("status", GameWIP::Status::Types::codeName(failure.status.code()))
                        .field("reason", failure.context)
                        .field("occurrences", failure.occurrences);
                    if(failure.backend.has_value())
                    {
                        record.field("backend", GameWIP::Game::RuntimeDiagnostics::InputEventFormat::backend(*failure.backend));
                    }
                    if(failure.device.has_value())
                    {
                        record.field("device_system_instance", failure.device->instance)
                            .field("device_slot", failure.device->slot)
                            .field("device_generation", failure.device->generation);
                    }
                    addStatusDetails(record, failure.status);
                    const bool captureLimit = failure.status.code() == GameWIP::Status::Types::Code::SizeLimitExceeded;
                    Logger::warn(LogArea::Input, record, captureLimit ? "Input report capture truncated" : "Input report rejected");
                }
            }
            else
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(
                    LogArea::Input,
                    "Failed to query invalid input report details",
                    invalidReportResult.status());
            }

            // Report decoder failures with their stage and retained status.
            const auto decoderFailureResult = input.decoderFailures();
            if(decoderFailureResult.ok())
            {
                for(const GameWIP::Input::Types::DecoderFailureInfo &failure : decoderFailureResult.value())
                {
                    Logger::Record record = Logger::record();
                    record.field("decoder", failure.decoderId)
                        .field("stage", decoderFailureStage(failure.stage))
                        .field("status", GameWIP::Status::Types::codeName(failure.status.code()));
                    addStatusDetails(record, failure.status);
                    Logger::warn(LogArea::Input, record, "Input decoder failed");
                }
            }
            else
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(
                    LogArea::Input,
                    "Failed to query input decoder failures",
                    decoderFailureResult.status());
            }

            // Report each distinct backend failure, keeping expected HID probes at Debug.
            const auto backendFailureResult = input.backendFailures();
            if(backendFailureResult.ok())
            {
                bool hasExpectedHidProbeFailure = false;
                bool hasRecoveredFallbackFailure = false;
                bool hasOtherBackendFailure = false;
                std::uint64_t recoveredFallbackOccurrences = 0;
                for(const GameWIP::Input::Types::BackendFailureInfo &failure : backendFailureResult.value())
                {
                    Logger::Record record = Logger::record();
                    record.field("status", GameWIP::Status::Types::codeName(failure.status.code()))
                        .field("reason", failure.context)
                        .field("occurrences", failure.occurrences)
                        .field("recovered_by_fallback", failure.recoveredByFallback);
                    if(failure.backend.has_value())
                    {
                        record.field("backend", GameWIP::Game::RuntimeDiagnostics::InputEventFormat::backend(*failure.backend));
                    }
                    if(failure.device.has_value())
                    {
                        record.field("device_system_instance", failure.device->instance)
                            .field("device_slot", failure.device->slot)
                            .field("device_generation", failure.device->generation);
                    }
                    addStatusDetails(record, failure.status);
                    if(expectedHidProbeFailure(failure))
                    {
                        hasExpectedHidProbeFailure = true;
                        Logger::debug(LogArea::Input, record, "HID interface skipped during discovery");
                    }
                    else if(failure.recoveredByFallback)
                    {
                        hasRecoveredFallbackFailure = true;
                        recoveredFallbackOccurrences += failure.occurrences;
                        Logger::debug(LogArea::Input, record, "HID direct input-report route unavailable; Raw Input fallback remains active");
                    }
                    else
                    {
                        hasOtherBackendFailure = true;
                        Logger::warn(LogArea::Input, record, "Input backend failed");
                    }
                }

                if(health.totalInvalidReports != 0 || health.totalDecoderFailures != 0 || hasOtherBackendFailure ||
                   health.totalBackendFailureDetailsOmitted != 0)
                {
                    Logger::warn(
                        LogArea::Input,
                        Logger::record()
                            .field("invalid_reports", health.totalInvalidReports)
                            .field("invalid_report_details_omitted", health.totalInvalidReportDetailsOmitted)
                            .field("backend_failures", health.totalBackendFailures)
                            .field("backend_failure_details_omitted", health.totalBackendFailureDetailsOmitted)
                            .field("decoder_failures", health.totalDecoderFailures),
                        "Input session reported failures");
                }
                else if(hasExpectedHidProbeFailure || hasRecoveredFallbackFailure)
                {
                    Logger::debug(
                        LogArea::Input,
                        Logger::record()
                            .field("backend_failures", health.totalBackendFailures)
                            .field("backend_failure_details_omitted", health.totalBackendFailureDetailsOmitted)
                            .field("recovered_hid_fallbacks", recoveredFallbackOccurrences)
                            .field("has_skipped_hid_interfaces", hasExpectedHidProbeFailure),
                        "Input session used HID fallbacks or skipped interfaces");
                }
            }
            else
            {
                GameWIP::Game::RuntimeDiagnostics::reportWarning(
                    LogArea::Input,
                    "Failed to query input backend failures",
                    backendFailureResult.status());
            }
        }
        else
        {
            GameWIP::Game::RuntimeDiagnostics::reportWarning(LogArea::Input, "Failed to query input health", healthStatus.status());
        }
    }

    bool finishInputSystem(Input::System &input, InputDetachCallback detach, void *context)
    {
        bool ok = true;

        // Detach native sources before closing Input.
        if(detach != nullptr)
        {
            const auto detachStatus = detach(context);
            if(!detachStatus.ok())
            {
                GameWIP::Game::RuntimeDiagnostics::reportFailure(LogArea::Input, "Failed to detach input source", detachStatus.status());
                ok = false;
            }
        }

        reportInputSystemHealth(input);

        // Close the portable session after all input sources are detached.
        const auto closeStatus = input.close();
        if(!closeStatus.ok())
        {
            GameWIP::Game::RuntimeDiagnostics::reportFailure(LogArea::Input, "Failed to close input system", closeStatus.status());
            ok = false;
        }
        else
        {
            Logger::info(LogArea::Input, "Input stopped");
        }

        return ok;
    }
} // namespace GameWIP::Game::RuntimeDiagnostics
