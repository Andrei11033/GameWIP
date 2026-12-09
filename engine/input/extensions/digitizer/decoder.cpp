/// @file decoder.cpp
/// @brief Registers and dispatches the optional HID Digitizer decoder.
#include "input/extensions/digitizer/decoder.h"
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include "input/system.h"

#include <memory>
#include <new>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    OperationResult DigitizerDecoder::start() noexcept
    {
        sources_.clear();
        return OperationResult::success();
    }

    void DigitizerDecoder::stop() noexcept
    {
        sources_.clear();
    }

    OperationResult DigitizerDecoder::processBatch(const DecoderBatchView &batch, DecoderWriter &writer) noexcept
    {
        try
        {
            if(auto result = updateSources(batch.sources, writer, batch.immediate); !result.ok())
            {
                return result;
            }
            if(auto result = updateElements(batch.elements, writer, batch.immediate); !result.ok())
            {
                return result;
            }
            if(auto result = updateObservations(batch.observations); !result.ok())
            {
                return result;
            }
            return synchronizeContacts(writer, batch.immediate);
        }
        catch(const std::bad_alloc &)
        {
            return OperationResult::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Input::Extensions::Digitizer::Internal

namespace GameWIP::Input::Extensions::Digitizer
{
    GameWIP::Status::Types::Result<void> addTo(GameWIP::Input::System &system) noexcept
    {
        try
        {
            GameWIP::Input::DecoderOptions options{};
            options.maximumProposals = 4'096;
            return system.addDecoder("hid-digitizer", std::make_unique<Internal::DigitizerDecoder>(), options);
        }
        catch(const std::bad_alloc &)
        {
            return GameWIP::Status::Types::Result<void>::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::OutOfMemory));
        }
    }
} // namespace GameWIP::Input::Extensions::Digitizer
