/// @file batch_descriptors.cpp
/// @brief Tracks backend descriptors exposed to Input decoders.

#include "input/internal/decoder_state.h"
#include "input/internal/system_state.h"
#include "input/internal/helpers/backend_writer_helpers.h"
#include "input/internal/helpers/decoder_helpers.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <string>
#include <utility>

namespace GameWIP::Input
{
    namespace
    {
        using OperationResult = GameWIP::Status::Types::Result<void>;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] OperationResult failure(StatusCode code) noexcept
        {
            return OperationResult::failure(GameWIP::Status::Types::Status(code));
        }

        [[nodiscard]] bool sameSource(
            const Internal::DecoderSourceRecord &record,
            const Types::DeviceInfo &device,
            const Types::SourceInfo &source) noexcept
        {
            return record.descriptor.origin == device.origin && record.descriptor.backend == source.backend &&
                   record.descriptor.backendName == source.backendName && record.descriptor.name == device.name &&
                   record.descriptor.logicalDevice == device.id && record.descriptor.manufacturer == device.manufacturer &&
                   record.descriptor.persistentKey == source.persistentKey && record.descriptor.identityConfidence == source.identityConfidence &&
                   record.descriptor.vendorId == source.vendorId && record.descriptor.productId == source.productId &&
                   record.descriptor.connected == source.active && record.descriptor.categories == source.categories;
        }

        [[nodiscard]] std::size_t sourceForElement(
            const Internal::SystemState &state,
            const Types::DeviceInfo &device,
            const Types::ElementInfo &element) noexcept
        {
            std::size_t matchingBackend = device.sources.size();
            std::size_t backendCount = 0;
            std::size_t matchingSource = device.sources.size();
            std::size_t matchingCount = 0;
            std::size_t explicitSource = device.sources.size();
            std::size_t explicitCount = 0;
            for(std::size_t index = 0; index < device.sources.size(); ++index)
            {
                const Types::SourceInfo &source = device.sources[index];
                if(source.backend != element.authoritativeBackend)
                {
                    continue;
                }

                matchingBackend = index;
                ++backendCount;
                if(!Internal::Helpers::belongsToSource(state, device, element, index))
                {
                    continue;
                }

                matchingSource = index;
                ++matchingCount;
                if(!source.persistentKey.empty() && !element.persistentKey.empty() &&
                   (element.persistentKey == source.persistentKey ||
                    (element.persistentKey.starts_with(source.persistentKey) && element.persistentKey.size() > source.persistentKey.size() &&
                     element.persistentKey[source.persistentKey.size()] == ':')))
                {
                    explicitSource = index;
                    ++explicitCount;
                }
            }

            if(explicitCount == 1)
            {
                return explicitSource;
            }
            if(explicitCount > 1)
            {
                return device.sources.size();
            }

            if(matchingCount == 1)
            {
                return matchingSource;
            }

            // A single backend source is unambiguous even without namespaced control keys.
            return backendCount == 1 ? matchingBackend : device.sources.size();
        }
    } // namespace

    GameWIP::Status::Types::Result<void> Internal::DecoderManager::updateDescriptors(SystemState &state)
    {
        // Reconcile source and element descriptors after inventory changes.
        refreshSourceBindings(state);

        std::size_t sourceCount = 0;
        std::size_t elementCount = 0;
        for(const Types::DeviceInfo &device : state.devices)
        {
            sourceCount += device.sources.size();
            elementCount += device.elements.size();
        }

        sources_.reserve(sources_.size() + sourceCount);
        elements_.reserve(elements_.size() + elementCount);
        sourceChanges_.reserve(sources_.size() + sourceCount);
        elementChanges_.reserve(elements_.size() + elementCount);
        elementRecordsBySlot_.assign(state.states.size(), 0);

        for(DecoderSourceRecord &source : sources_)
        {
            source.seen = false;
        }
        for(DecoderElementRecord &element : elements_)
        {
            element.seen = false;
        }

        // Publish source descriptor changes and assign stable source references.
        for(const Types::DeviceInfo &device : state.devices)
        {
            for(std::size_t sourceIndex = 0; sourceIndex < device.sources.size(); ++sourceIndex)
            {
                const Types::SourceInfo &source = device.sources[sourceIndex];
                std::string key = Internal::Helpers::sourceKey(device, source, sourceIndex);
                auto record = std::find_if(
                    sources_.begin(),
                    sources_.end(),
                    [&key](const auto &candidate)
                    {
                        return candidate.key == key;
                    });
                if(record == sources_.end() && source.persistentKey.empty())
                {
                    record = std::find_if(
                        sources_.begin(),
                        sources_.end(),
                        [&state, &device, &source, sourceIndex](const auto &candidate)
                        {
                            return candidate.descriptor.persistentKey.empty() && candidate.descriptor.backend == source.backend &&
                                   candidate.descriptor.backendName == source.backendName && candidate.descriptor.vendorId == source.vendorId &&
                                   candidate.descriptor.productId == source.productId &&
                                   state.resolveDeviceId(candidate.device) == state.resolveDeviceId(device.id) &&
                                   candidate.sourceIndex == sourceIndex;
                        });
                }
                if(record == sources_.end())
                {
                    if(nextSourceId_ == 0)
                    {
                        return failure(StatusCode::SizeLimitExceeded);
                    }

                    sources_.push_back({.key = key, .id = BackendSourceRef{nextSourceId_++}});
                    record = std::prev(sources_.end());
                }

                const bool added = !record->reported;
                const bool changed = added || !sameSource(*record, device, source);
                const bool capabilitiesChanged = added || record->descriptor.categories != source.categories;
                record->seen = true;
                record->key = std::move(key);
                record->device = device.id;
                record->sourceIndex = sourceIndex;
                record->transportLocator = source.transportLocator;
                if(changed)
                {
                    record->descriptor.origin = device.origin;
                    record->descriptor.backend = source.backend;
                    record->descriptor.backendName = source.backendName;
                    record->descriptor.logicalDevice = device.id;
                    record->descriptor.name = device.name;
                    record->descriptor.manufacturer = device.manufacturer;
                    record->descriptor.persistentKey = source.persistentKey;
                    record->descriptor.identityConfidence = source.identityConfidence;
                    record->descriptor.vendorId = source.vendorId;
                    record->descriptor.productId = source.productId;
                    record->descriptor.connected = source.active;
                    record->descriptor.categories = source.categories;
                    sourceChanges_.push_back({
                        .change = added ? DescriptorChange::Added : DescriptorChange::Updated,
                        .source = record->id,
                        .descriptor = record->descriptor.view(),
                    });
                    record->reported = true;
                }
                deviceMetadataDirty_ = deviceMetadataDirty_ || capabilitiesChanged;
            }
        }

        for(DecoderSourceRecord &record : sources_)
        {
            if(record.seen || !record.reported)
            {
                continue;
            }

            sourceChanges_.push_back({
                .change = DescriptorChange::Removed,
                .source = record.id,
                .descriptor = record.descriptor.view(),
            });
            record.reported = false;
            deviceMetadataDirty_ = true;
        }

        // Publish element descriptor changes against their owning source.
        for(const Types::DeviceInfo &device : state.devices)
        {
            for(const Types::ElementInfo &element : device.elements)
            {
                bool decodedElement = false;
                for(const Entry &entry : entries_)
                {
                    const auto ownedElement = std::find_if(
                        entry.elements.begin(),
                        entry.elements.end(),
                        [&state, &element](const auto &candidate)
                        {
                            return state.resolveElementId(candidate.element) == element.id;
                        });
                    if(ownedElement != entry.elements.end())
                    {
                        decodedElement = true;
                        break;
                    }
                }
                if(decodedElement)
                {
                    continue;
                }

                const std::size_t sourceIndex = sourceForElement(state, device, element);
                if(sourceIndex == device.sources.size())
                {
                    continue;
                }

                const std::string sourceIdentity = Internal::Helpers::sourceKey(device, device.sources[sourceIndex], sourceIndex);
                const auto source = std::find_if(
                    sources_.begin(),
                    sources_.end(),
                    [&sourceIdentity](const auto &candidate)
                    {
                        return candidate.key == sourceIdentity;
                    });
                if(source == sources_.end())
                {
                    continue;
                }

                std::string key = std::to_string(source->id.value);
                key.push_back(':');
                key.append(element.persistentKey.empty() ? std::to_string(element.id.slot) : element.persistentKey);
                auto record = std::find_if(
                    elements_.begin(),
                    elements_.end(),
                    [&key](const auto &candidate)
                    {
                        return candidate.key == key;
                    });
                if(record == elements_.end())
                {
                    if(nextElementSlot_ == 0)
                    {
                        return failure(StatusCode::SizeLimitExceeded);
                    }

                    elements_.push_back({
                        .key = std::move(key),
                        .id = BackendElementRef{source->id, nextElementSlot_++},
                    });
                    record = std::prev(elements_.end());
                }

                const bool added = !record->reported;
                const bool changed = added || record->element != element.id || record->descriptor.name != element.name ||
                                     record->descriptor.persistentKey != element.persistentKey || record->descriptor.identity != element.identity ||
                                     record->descriptor.categories != element.categories || record->descriptor.controlKind != element.controlKind ||
                                     record->descriptor.kind != element.kind || record->descriptor.reporting != element.reporting ||
                                     record->descriptor.provenance != element.provenance ||
                                     !Internal::Helpers::sameComponents(record->descriptor.components, element.components);
                record->seen = true;
                record->element = element.id;
                if(element.id.slot != 0 && element.id.slot <= elementRecordsBySlot_.size())
                {
                    std::uint32_t &recordIndex = elementRecordsBySlot_[element.id.slot - 1];
                    if(recordIndex == 0)
                    {
                        const std::size_t index = static_cast<std::size_t>(record - elements_.begin());
                        if(index >= std::numeric_limits<std::uint32_t>::max())
                        {
                            return failure(StatusCode::SizeLimitExceeded);
                        }
                        recordIndex = static_cast<std::uint32_t>(index + 1);
                    }
                }
                if(changed)
                {
                    standardIdsDirty_ = true;
                    record->descriptor.name = element.name;
                    record->descriptor.persistentKey = element.persistentKey;
                    record->descriptor.identity = element.identity;
                    record->descriptor.categories = element.categories;
                    record->descriptor.controlKind = element.controlKind;
                    record->descriptor.kind = element.kind;
                    record->descriptor.reporting = element.reporting;
                    record->descriptor.components = element.components;
                    record->descriptor.provenance = element.provenance;
                    elementChanges_.push_back({
                        .change = added ? DescriptorChange::Added : DescriptorChange::Updated,
                        .element = record->id,
                        .descriptor = record->descriptor.view(),
                    });
                    record->reported = true;
                }
            }
        }

        for(DecoderElementRecord &record : elements_)
        {
            if(record.seen || !record.reported)
            {
                continue;
            }

            elementChanges_.push_back({
                .change = DescriptorChange::Removed,
                .element = record.id,
                .descriptor = record.descriptor.view(),
            });
            standardIdsDirty_ = true;
            record.reported = false;
        }

        return OperationResult::success();
    }
} // namespace GameWIP::Input
