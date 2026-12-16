/// @file decoder.cpp
/// @brief Registers the optional generic HID control decoder.
#include "input/extensions/hid_controls/decoder.h"
#include "input/extensions/hid_controls/internal/decoder_impl.h"

#include "input/system.h"

#include <memory>
#include <new>

namespace GameWIP::Input::Extensions::HidControls::Internal
{
    OperationResult HidControlsDecoder::processBatch(const DecoderBatchView &batch, DecoderWriter &writer) noexcept
    {
        if(batch.sources.empty() && batch.elements.empty())
        {
            return OperationResult::success();
        }

        try
        {
            updateSources(batch.sources);
            updateElements(batch.elements);
            return reconcile(writer);
        }
        catch(const std::bad_alloc &)
        {
            return OperationResult::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }
    }

    OperationResult HidControlsDecoder::start() noexcept
    {
        sources_.clear();
        elements_.clear();
        return OperationResult::success();
    }

    void HidControlsDecoder::stop() noexcept
    {
        sources_.clear();
        elements_.clear();
    }
} // namespace GameWIP::Input::Extensions::HidControls::Internal

namespace GameWIP::Input::Extensions::HidControls
{
    GameWIP::Status::Types::Result<void> addTo(GameWIP::Input::System &system) noexcept
    {
        try
        {
            GameWIP::Input::DecoderOptions options{};
            options.sourceObservations = false;
            options.maximumProposals = 262'144;
            return system.addDecoder("hid-generic-controls", std::make_unique<Internal::HidControlsDecoder>(), options);
        }
        catch(const std::bad_alloc &)
        {
            return GameWIP::Status::Types::Result<void>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Input::Extensions::HidControls
