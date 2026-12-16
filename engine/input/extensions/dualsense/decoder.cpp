/// @file decoder.cpp
/// @brief Registers the optional DualSense decoder.
#include "input/extensions/dualsense/decoder.h"
#include "input/extensions/dualsense/internal/decoder_impl.h"

#include "input/system.h"

#include <memory>
#include <new>

namespace GameWIP::Input::Extensions::DualSense
{
    namespace
    {
        // A capture can contain many high-rate sensor reports and one proposal per changed control.
        constexpr std::size_t kMaximumProposals = 16'384;

        // Windows reports the maximum size across all Feature reports for a HID collection.
        constexpr std::size_t kMaximumFeatureReportBytes = 65'536;
    } // namespace

    /// ------------------------------------------------------------
    /// Optional decoder registration
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Result<void> addTo(GameWIP::Input::System &system) noexcept
    {
        try
        {
            DecoderOptions options{};
            options.sourceObservations = false;
            options.rawReports = true;
            options.featureReports = true;
            options.maximumProposals = kMaximumProposals;
            options.maximumFeatureReportBytes = kMaximumFeatureReportBytes;

            return system.addDecoder("dualsense", std::make_unique<Internal::DualSenseDecoder>(), options);
        }
        catch(const std::bad_alloc &)
        {
            return GameWIP::Status::Types::Result<void>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Input::Extensions::DualSense
