/// @file decoder_helpers.cpp
/// @brief Implements shared private helpers for Input decoders.
#include "input/internal/helpers/decoder_helpers.h"

namespace GameWIP::Input::Internal::Helpers
{
    std::string sourceKey(const Types::DeviceInfo &device, const Types::SourceInfo &source, std::size_t sourceIndex)
    {
        std::string key = std::to_string(static_cast<unsigned int>(source.backend));
        key.push_back(':');
        if(!source.persistentKey.empty())
        {
            key.append(std::to_string(source.persistentKey.size()));
            key.push_back(':');
            key.append(source.persistentKey);
            return key;
        }

        key.append(std::to_string(device.id.instance));
        key.push_back(':');
        key.append(std::to_string(device.id.slot));
        key.push_back(':');
        key.append(std::to_string(sourceIndex));
        return key;
    }

    std::string sourceElementKey(std::string_view sourceKey, std::string_view elementKey)
    {
        std::string key{sourceKey};
        if(!key.empty())
        {
            key.append(":decoder:");
        }
        key.append(std::to_string(elementKey.size()));
        key.push_back(':');
        key.append(elementKey);
        return key;
    }

    std::string sharedDecoderElementKey(std::string_view elementKey)
    {
        std::string key{"decoder:"};
        key.append(std::to_string(elementKey.size()));
        key.push_back(':');
        key.append(elementKey);
        return key;
    }
} // namespace GameWIP::Input::Internal::Helpers
