/// @file decoder_assignments.cpp
/// @brief Assigns deterministic, device-local StandardIds to HID control groups.
#include "input/extensions/hid_controls/internal/decoder_impl.h"

#include "input/standard.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <vector>

namespace GameWIP::Input::Extensions::HidControls::Internal
{
    namespace
    {
        struct ControlCandidate
        {
            Types::DeviceId device{};
            BackendElementRef element{};
            BackendSourceRef source{};
            Types::HidControlId hid{};
            Types::ValueKind kind = Types::ValueKind::None;
            Types::ReportingMode reporting = Types::ReportingMode::Absolute;
            Types::ControlCategory categories = Types::ControlCategory::None;
            Types::ControlCategory category = Types::ControlCategory::None;
            std::size_t elementIndex = 0;
            std::size_t groupEnd = 0;
            bool hasStandard = false;
        };

        [[nodiscard]] Types::ControlCategory bindingCategory(Types::ControlCategory categories) noexcept
        {
            // Choose one stable binding category when a control has several descriptive categories.
            constexpr Types::ControlCategory candidates[]{
                Types::ControlCategory::Key,
                Types::ControlCategory::Button,
                Types::ControlCategory::Axis,
                Types::ControlCategory::Slider,
                Types::ControlCategory::Hat,
                Types::ControlCategory::Dial,
                Types::ControlCategory::Wheel,
                Types::ControlCategory::Touch,
                Types::ControlCategory::Sensor,
                Types::ControlCategory::Pointer,
                Types::ControlCategory::Switch,
            };
            for(const Types::ControlCategory candidate : candidates)
            {
                if(Types::hasCategory(categories, candidate))
                {
                    return candidate;
                }
            }
            return Types::ControlCategory::None;
        }

        [[nodiscard]] bool sameControlGroup(const ControlCandidate &left, const ControlCandidate &right) noexcept
        {
            return left.device == right.device && left.kind == right.kind && left.reporting == right.reporting && left.hid == right.hid;
        }

        [[nodiscard]] bool hasOtherStandardIdentity(const ElementState &element) noexcept
        {
            if(!element.identity.standard.has_value())
            {
                return false;
            }
            if(!Types::isGenericStandardId(*element.identity.standard))
            {
                return true;
            }
            return element.publishedStandard != element.identity.standard;
        }

        [[nodiscard]] bool controlGroupLess(const ControlCandidate &left, const ControlCandidate &right) noexcept
        {
            const auto leftKey = std::tuple{
                left.device.instance,
                left.device.slot,
                left.device.generation,
                left.kind,
                left.reporting,
                left.hid.usagePage,
                left.hid.usage,
                left.hid.collection,
                left.hid.reportId,
                left.hid.component,
                left.source.value,
                left.element.slot,
            };
            const auto rightKey = std::tuple{
                right.device.instance,
                right.device.slot,
                right.device.generation,
                right.kind,
                right.reporting,
                right.hid.usagePage,
                right.hid.usage,
                right.hid.collection,
                right.hid.reportId,
                right.hid.component,
                right.source.value,
                right.element.slot,
            };
            return leftKey < rightKey;
        }

        [[nodiscard]] bool controlNumberLess(const ControlCandidate &left, const ControlCandidate &right) noexcept
        {
            const auto leftKey = std::tuple{
                left.device.instance,
                left.device.slot,
                left.device.generation,
                left.category,
                left.hid.usagePage,
                left.hid.usage,
                left.hid.collection,
                left.hid.reportId,
                left.hid.component,
                left.kind,
                left.reporting,
                left.source.value,
                left.element.slot,
            };
            const auto rightKey = std::tuple{
                right.device.instance,
                right.device.slot,
                right.device.generation,
                right.category,
                right.hid.usagePage,
                right.hid.usage,
                right.hid.collection,
                right.hid.reportId,
                right.hid.component,
                right.kind,
                right.reporting,
                right.source.value,
                right.element.slot,
            };
            return leftKey < rightKey;
        }
    } // namespace

    OperationResult HidControlsDecoder::reconcile(DecoderWriter &writer)
    {
        // Recompute assignments from the current descriptor set.
        for(ElementState &element : elements_)
        {
            element.desiredStandard.reset();
        }

        // Index reported sources before collecting controls with HID identity.
        std::vector<const SourceState *> reportedSources{};
        reportedSources.reserve(sources_.size());
        for(const SourceState &source : sources_)
        {
            if(source.reported)
            {
                reportedSources.push_back(&source);
            }
        }
        std::sort(
            reportedSources.begin(),
            reportedSources.end(),
            [](const SourceState *left, const SourceState *right)
            {
                return left->id.value < right->id.value;
            });

        std::vector<ControlCandidate> candidates{};
        candidates.reserve(elements_.size());

        for(std::size_t elementIndex = 0; elementIndex < elements_.size(); ++elementIndex)
        {
            const ElementState &element = elements_[elementIndex];
            if(!element.reported || !element.identity.hid.has_value() || !element.identity.hid->isValid())
            {
                continue;
            }
            const auto source = std::lower_bound(
                reportedSources.begin(),
                reportedSources.end(),
                element.id.source.value,
                [](const SourceState *candidate, std::uint64_t id)
                {
                    return candidate->id.value < id;
                });
            if(source == reportedSources.end() || (*source)->id != element.id.source || !(*source)->logicalDevice.isValid())
            {
                continue;
            }

            candidates.push_back({
                .device = (*source)->logicalDevice,
                .element = element.id,
                .source = (*source)->id,
                .hid = *element.identity.hid,
                .kind = element.kind,
                .reporting = element.reporting,
                .categories = element.categories,
                .elementIndex = elementIndex,
                .hasStandard = hasOtherStandardIdentity(element),
            });
        }

        // Merge identical HID controls reported by multiple sources.
        std::sort(candidates.begin(), candidates.end(), controlGroupLess);

        std::vector<std::size_t> numberedGroups{};
        numberedGroups.reserve(candidates.size());
        std::size_t groupBegin = 0;
        while(groupBegin < candidates.size())
        {
            std::size_t groupEnd = groupBegin + 1U;
            while(groupEnd < candidates.size() && sameControlGroup(candidates[groupBegin], candidates[groupEnd]))
            {
                candidates[groupBegin].categories |= candidates[groupEnd].categories;
                candidates[groupBegin].hasStandard = candidates[groupBegin].hasStandard || candidates[groupEnd].hasStandard;
                ++groupEnd;
            }

            ControlCandidate &candidate = candidates[groupBegin];
            candidate.groupEnd = groupEnd;
            candidate.category = bindingCategory(candidate.categories);
            if(!candidate.hasStandard && candidate.category != Types::ControlCategory::None)
            {
                numberedGroups.push_back(groupBegin);
            }
            groupBegin = groupEnd;
        }

        // Number logical controls deterministically within each device and category.
        std::sort(
            numberedGroups.begin(),
            numberedGroups.end(),
            [&candidates](std::size_t leftIndex, std::size_t rightIndex)
            {
                return controlNumberLess(candidates[leftIndex], candidates[rightIndex]);
            });

        Types::DeviceId currentDevice{};
        Types::ControlCategory currentCategory = Types::ControlCategory::None;
        std::uint32_t categoryIndex = 0;
        for(const std::size_t groupIndex : numberedGroups)
        {
            ControlCandidate &candidate = candidates[groupIndex];
            if(candidate.device != currentDevice || candidate.category != currentCategory)
            {
                currentDevice = candidate.device;
                currentCategory = candidate.category;
                categoryIndex = 0;
            }
            if(categoryIndex >= 0x001F'FFFFU)
            {
                return OperationResult::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::SizeLimitExceeded));
            }
            const Types::StandardId standard = Standard::Generic::fromCategory(candidate.category, ++categoryIndex);
            if(!standard.isValid())
            {
                return OperationResult::failure(GameWIP::Status::Types::Status(GameWIP::Status::Types::Code::SizeLimitExceeded));
            }

            for(std::size_t member = groupIndex; member < candidate.groupEnd; ++member)
            {
                elements_[candidates[member].elementIndex].desiredStandard = standard;
            }
        }

        // Publish only changed identities, then discard retired descriptors.
        for(ElementState &element : elements_)
        {
            if(element.publishedStandard == element.desiredStandard)
            {
                continue;
            }
            const auto result = writer.setStandardId(element.id, element.desiredStandard);
            if(!result.ok())
            {
                return OperationResult::failure(result.status());
            }
            element.publishedStandard = element.desiredStandard;
        }

        elements_.erase(
            std::remove_if(
                elements_.begin(),
                elements_.end(),
                [](const ElementState &element)
                {
                    return !element.reported;
                }),
            elements_.end());
        sources_.erase(
            std::remove_if(
                sources_.begin(),
                sources_.end(),
                [this](const SourceState &source)
                {
                    return !source.reported && std::none_of(
                                                   elements_.begin(),
                                                   elements_.end(),
                                                   [&source](const ElementState &element)
                                                   {
                                                       return element.id.source == source.id;
                                                   });
                }),
            sources_.end());
        return OperationResult::success();
    }
} // namespace GameWIP::Input::Extensions::HidControls::Internal
