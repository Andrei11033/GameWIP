/// @file decoder_descriptors.cpp
/// @brief Tracks HID source and control descriptors for generic assignment.
#include "input/extensions/hid_controls/internal/decoder_impl.h"

#include <algorithm>
#include <iterator>

namespace GameWIP::Input::Extensions::HidControls::Internal
{
    void HidControlsDecoder::updateSources(std::span<const SourceChangeView> changes)
    {
        for(const SourceChangeView &change : changes)
        {
            auto source = std::find_if(
                sources_.begin(),
                sources_.end(),
                [&change](const SourceState &candidate)
                {
                    return candidate.id == change.source;
                });
            if(source == sources_.end())
            {
                sources_.push_back({.id = change.source});
                source = std::prev(sources_.end());
            }

            if(change.change == DescriptorChange::Removed)
            {
                source->reported = false;
                continue;
            }

            source->logicalDevice = change.descriptor.logicalDevice;
            source->reported = true;
        }
    }

    void HidControlsDecoder::updateElements(std::span<const ElementChangeView> changes)
    {
        for(const ElementChangeView &change : changes)
        {
            auto element = std::find_if(
                elements_.begin(),
                elements_.end(),
                [&change](const ElementState &candidate)
                {
                    return candidate.id == change.element;
                });
            if(element == elements_.end())
            {
                elements_.push_back({.id = change.element});
                element = std::prev(elements_.end());
            }

            if(change.change == DescriptorChange::Removed)
            {
                element->reported = false;
                continue;
            }

            element->identity = change.descriptor.identity;
            element->categories = change.descriptor.categories;
            element->kind = change.descriptor.kind;
            element->reporting = change.descriptor.reporting;
            element->reported = true;
        }
    }
} // namespace GameWIP::Input::Extensions::HidControls::Internal
