/// @file health.cpp
/// @brief Tracks bounded session health diagnostics.

#include "input/internal/system_state.h"

#include <new>

namespace GameWIP::Input::Internal
{
    void SystemState::recordInvalidReport(
        GameWIP::Status::Types::Code code,
        std::string_view context,
        std::optional<Types::BackendKind> backend,
        std::optional<Types::DeviceId> device,
        std::optional<GameWIP::Status::Types::NativeCode> nativeCode) noexcept
    {
        const GameWIP::Status::Types::Status status =
            nativeCode.has_value() ? GameWIP::Status::Types::Status::withDiagnostic(code, *nativeCode) : GameWIP::Status::Types::Status(code);
        recordInvalidReport(status, context, backend, device);
    }

    void SystemState::recordInvalidReport(
        const GameWIP::Status::Types::Status &status,
        std::string_view context,
        std::optional<Types::BackendKind> backend,
        std::optional<Types::DeviceId> device) noexcept
    {
        if(status.ok())
        {
            return;
        }

        ++health.totalInvalidReports;
        pendingDiscontinuity = true;

        // Reuse an existing reason record for repeated reports.
        const GameWIP::Status::Types::Diagnostic *diagnostic = status.diagnostic();
        const std::optional<GameWIP::Status::Types::NativeCode> nativeCode = diagnostic == nullptr ? std::nullopt : diagnostic->nativeCode;
        const std::string_view message = diagnostic == nullptr ? std::string_view{} : std::string_view{diagnostic->message};
        for(Types::InvalidReportFailureInfo &failure : invalidReportFailures)
        {
            const GameWIP::Status::Types::Diagnostic *recordedDiagnostic = failure.status.diagnostic();
            const std::optional<GameWIP::Status::Types::NativeCode> recordedNativeCode =
                recordedDiagnostic == nullptr ? std::nullopt : recordedDiagnostic->nativeCode;
            const std::string_view recordedMessage =
                recordedDiagnostic == nullptr ? std::string_view{} : std::string_view{recordedDiagnostic->message};
            if(failure.backend == backend && failure.device == device && failure.context == context && failure.status.code() == status.code() &&
               recordedNativeCode == nativeCode && recordedMessage == message)
            {
                ++failure.occurrences;
                return;
            }
        }

        if(invalidReportFailures.size() >= kMaximumInvalidReportDetails)
        {
            ++health.totalInvalidReportDetailsOmitted;
            return;
        }

        // Allocate detail storage only for a new invalid-report reason.
        try
        {
            if(invalidReportFailures.capacity() < kMaximumInvalidReportDetails)
            {
                invalidReportFailures.reserve(kMaximumInvalidReportDetails);
            }

            invalidReportFailures.push_back({
                .backend = backend,
                .device = device,
                .context = context,
                .status = status,
                .occurrences = 1,
            });
        }
        catch(...)
        {
            ++health.totalInvalidReportDetailsOmitted;
        }
    }

    void SystemState::recordBackendFailure(
        std::optional<Types::BackendKind> backend,
        std::optional<Types::DeviceId> device,
        std::string_view context,
        const GameWIP::Status::Types::Status &status,
        bool recoveredByFallback) noexcept
    {
        if(status.ok())
        {
            return;
        }

        ++health.totalBackendFailures;

        const GameWIP::Status::Types::Diagnostic *diagnostic = status.diagnostic();
        for(Types::BackendFailureInfo &failure : backendFailureDetails)
        {
            const GameWIP::Status::Types::Diagnostic *recordedDiagnostic = failure.status.diagnostic();
            const std::optional<GameWIP::Status::Types::NativeCode> nativeCode = diagnostic == nullptr ? std::nullopt : diagnostic->nativeCode;
            const std::optional<GameWIP::Status::Types::NativeCode> recordedNativeCode =
                recordedDiagnostic == nullptr ? std::nullopt : recordedDiagnostic->nativeCode;
            const std::string_view message = diagnostic == nullptr ? std::string_view{} : std::string_view{diagnostic->message};
            const std::string_view recordedMessage =
                recordedDiagnostic == nullptr ? std::string_view{} : std::string_view{recordedDiagnostic->message};
            if(failure.backend == backend && failure.device == device && failure.context == context && failure.status.code() == status.code() &&
               failure.recoveredByFallback == recoveredByFallback && nativeCode == recordedNativeCode && message == recordedMessage)
            {
                ++failure.occurrences;
                return;
            }
        }

        if(backendFailureDetails.size() >= kMaximumBackendFailureDetails)
        {
            ++health.totalBackendFailureDetailsOmitted;
            return;
        }

        try
        {
            if(backendFailureDetails.capacity() < kMaximumBackendFailureDetails)
            {
                backendFailureDetails.reserve(kMaximumBackendFailureDetails);
            }

            backendFailureDetails.push_back({
                .backend = backend,
                .device = device,
                .context = context,
                .status = status,
                .occurrences = 1,
                .recoveredByFallback = recoveredByFallback,
            });
        }
        catch(const std::bad_alloc &)
        {
            ++health.totalBackendFailureDetailsOmitted;
        }
        catch(...)
        {
            ++health.totalBackendFailureDetailsOmitted;
        }
    }
} // namespace GameWIP::Input::Internal
