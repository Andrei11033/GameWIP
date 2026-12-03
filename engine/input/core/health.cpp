/// @file health.cpp
/// @brief Tracks bounded session health diagnostics.

#include "input/internal/system_state.h"

namespace GameWIP::Input::Internal
{
    void SystemState::recordInvalidReport(
        GameWIP::Status::Types::Code code,
        std::string_view context,
        std::optional<Types::BackendKind> backend,
        std::optional<Types::DeviceId> device,
        std::optional<GameWIP::Status::Types::NativeCode> nativeCode) noexcept
    {
        ++health.totalInvalidReports;
        pendingDiscontinuity = true;

        // Reuse an existing reason record for repeated reports.
        for(Types::InvalidReportFailureInfo &failure : invalidReportFailures)
        {
            const GameWIP::Status::Types::Diagnostic *diagnostic = failure.status.diagnostic();
            const std::optional<GameWIP::Status::Types::NativeCode> recordedNativeCode =
                diagnostic == nullptr ? std::nullopt : diagnostic->nativeCode;
            if(failure.backend == backend && failure.device == device && failure.context == context && failure.status.code() == code &&
               recordedNativeCode == nativeCode)
            {
                ++failure.occurrences;
                return;
            }
        }

        // Allocate detail storage only for a new invalid-report reason.
        try
        {
            const GameWIP::Status::Types::Status failureStatus =
                nativeCode.has_value() ? GameWIP::Status::Types::Status::withDiagnostic(code, *nativeCode) : GameWIP::Status::Types::Status(code);
            invalidReportFailures.push_back({
                .backend = backend,
                .device = device,
                .context = context,
                .status = failureStatus,
                .occurrences = 1,
            });
        }
        catch(...)
        {
            ++health.totalInvalidReportDetailsOmitted;
        }
    }
} // namespace GameWIP::Input::Internal
