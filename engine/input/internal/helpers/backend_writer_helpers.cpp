/// @file backend_writer_helpers.cpp
/// @brief Shared descriptor and source helpers for Input backends.

#include "input/internal/helpers/backend_writer_helpers.h"
#include "input/internal/system_state.h"

#include <algorithm>

namespace GameWIP::Input::Internal::Helpers
{
    bool hasActiveSource(const Types::DeviceInfo &device) noexcept
    {
        return std::any_of(
            device.sources.begin(),
            device.sources.end(),
            [](const Types::SourceInfo &source)
            {
                return source.active;
            });
    }

    Types::DeviceCategory sourceCategories(std::span<const Types::SourceInfo> sources) noexcept
    {
        Types::DeviceCategory categories = Types::DeviceCategory::None;
        for(const Types::SourceInfo &source : sources)
        {
            categories |= source.categories;
        }
        return categories;
    }

    std::string_view preferredDeviceName(const SystemState &state, std::span<const Types::SourceInfo> sources, std::string_view fallback) noexcept
    {
        const Types::SourceInfo *selected = nullptr;
        BackendPriorityRegistration selectedPriority{};
        for(const Types::SourceInfo &source : sources)
        {
            if(source.deviceName.empty())
            {
                continue;
            }

            const BackendPriorityRegistration priority = backendPriority(state, source.backend);
            if(selected == nullptr || priority.priorities.deviceName > selectedPriority.priorities.deviceName ||
               (priority.priorities.deviceName == selectedPriority.priorities.deviceName &&
                priority.registrationOrder < selectedPriority.registrationOrder))
            {
                selected = &source;
                selectedPriority = priority;
            }
        }

        return selected == nullptr ? fallback : std::string_view{selected->deviceName};
    }

    Types::BackendKind controlNameBackend(const Types::ElementInfo &element) noexcept
    {
        return element.nameBackend == Types::BackendKind::Synthetic ? element.authoritativeBackend : element.nameBackend;
    }

    bool controlNameBackendWins(const SystemState &state, Types::BackendKind candidate, Types::BackendKind current) noexcept
    {
        if(candidate == current)
        {
            return true;
        }

        const BackendPriorityRegistration candidatePriority = backendPriority(state, candidate);
        const BackendPriorityRegistration currentPriority = backendPriority(state, current);
        return candidatePriority.priorities.controlName > currentPriority.priorities.controlName ||
               (candidatePriority.priorities.controlName == currentPriority.priorities.controlName &&
                candidatePriority.registrationOrder < currentPriority.registrationOrder);
    }

    std::size_t findMergeTarget(const SystemState &state, const Types::DeviceInfo &device) noexcept
    {
        if(device.persistentKey.empty() ||
           static_cast<unsigned int>(device.identityConfidence) < static_cast<unsigned int>(Types::IdentityConfidence::ConnectionPath))
        {
            return state.devices.size();
        }

        for(std::size_t index = 0; index < state.devices.size(); ++index)
        {
            const Types::DeviceInfo &candidate = state.devices[index];
            if(candidate.persistentKey == device.persistentKey &&
               static_cast<unsigned int>(candidate.identityConfidence) >= static_cast<unsigned int>(Types::IdentityConfidence::ConnectionPath))
            {
                return index;
            }
        }

        const auto alias = std::find_if(
            state.deviceIdentityAliases.begin(),
            state.deviceIdentityAliases.end(),
            [&device](const SystemState::DeviceIdentityAlias &entry)
            {
                return entry.key == device.persistentKey;
            });
        if(alias != state.deviceIdentityAliases.end())
        {
            const std::size_t index = state.findDeviceIndex(alias->device);
            if(index != state.devices.size() && static_cast<unsigned int>(state.devices[index].identityConfidence) >=
                                                    static_cast<unsigned int>(Types::IdentityConfidence::ConnectionPath))
            {
                return index;
            }
        }

        return state.devices.size();
    }

    bool hasSource(const Types::DeviceInfo &device, const Types::SourceInfo &source) noexcept
    {
        if(source.persistentKey.empty())
        {
            return false;
        }

        return std::any_of(
            device.sources.begin(),
            device.sources.end(),
            [&source](const Types::SourceInfo &candidate)
            {
                return candidate.backend == source.backend && candidate.persistentKey == source.persistentKey;
            });
    }

    bool hasElementKey(const Types::DeviceInfo &device, const Types::ElementInfo &element) noexcept
    {
        if(element.persistentKey.empty())
        {
            return false;
        }

        return std::any_of(
            device.elements.begin(),
            device.elements.end(),
            [&element](const Types::ElementInfo &candidate)
            {
                return candidate.persistentKey == element.persistentKey;
            });
    }

    bool sameComponents(std::span<const Types::ComponentInfo> left, std::span<const Types::ComponentInfo> right) noexcept
    {
        if(left.size() != right.size())
        {
            return false;
        }

        for(std::size_t index = 0; index < left.size(); ++index)
        {
            const Types::NumericInfo &a = left[index].numeric;
            const Types::NumericInfo &b = right[index].numeric;
            if(left[index].index != right[index].index || left[index].name != right[index].name || a.nativeStorage != b.nativeStorage ||
               a.normalization != b.normalization || a.minimum != b.minimum || a.maximum != b.maximum || a.neutral != b.neutral || a.unit != b.unit ||
               a.unitExponent != b.unitExponent || a.nullStateSupported != b.nullStateSupported)
            {
                return false;
            }
        }

        return true;
    }

    bool elementKeyBelongsToSource(const Types::ElementInfo &element, const Types::SourceInfo &source) noexcept
    {
        if(source.persistentKey.empty() || element.persistentKey.empty())
        {
            return false;
        }

        return element.persistentKey == source.persistentKey ||
               (element.persistentKey.size() > source.persistentKey.size() && element.persistentKey.starts_with(source.persistentKey) &&
                element.persistentKey[source.persistentKey.size()] == ':');
    }

    bool belongsToSource(
        const SystemState &state,
        const Types::DeviceInfo &device,
        const Types::ElementInfo &element,
        std::size_t sourceIndex) noexcept
    {
        if(sourceIndex >= device.sources.size())
        {
            return false;
        }

        const Types::SourceInfo &source = device.sources[sourceIndex];
        if(element.authoritativeBackend != source.backend)
        {
            return false;
        }

        bool hasExplicitOwnership = false;
        for(const SystemState::ElementSourceBinding &binding : state.elementSourceBindings)
        {
            if(binding.element != element.id || binding.device != device.id)
            {
                continue;
            }

            hasExplicitOwnership = true;
            if(binding.sourceIndex == sourceIndex)
            {
                return true;
            }
        }
        if(elementKeyBelongsToSource(element, source))
        {
            return true;
        }
        if(hasExplicitOwnership)
        {
            return false;
        }

        const std::size_t backendSourceCount = static_cast<std::size_t>(std::count_if(
            device.sources.begin(),
            device.sources.end(),
            [&source](const Types::SourceInfo &candidate)
            {
                return candidate.backend == source.backend;
            }));
        return backendSourceCount == 1;
    }

    bool hasActiveElementSource(
        const SystemState &state,
        const Types::DeviceInfo &device,
        const Types::ElementInfo &element,
        std::size_t excludedSource) noexcept
    {
        for(std::size_t index = 0; index < device.sources.size(); ++index)
        {
            if(index != excludedSource && device.sources[index].active && belongsToSource(state, device, element, index))
            {
                return true;
            }
        }

        return false;
    }
} // namespace GameWIP::Input::Internal::Helpers
