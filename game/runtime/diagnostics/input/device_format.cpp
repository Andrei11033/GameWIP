/// @file device_format.cpp
/// @brief Formats Input device summaries for diagnostics.

#include "event_format.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GameWIP::Game::RuntimeDiagnostics::InputEventFormat
{
    namespace Input = GameWIP::Input;

    /// ------------------------------------------------------------
    /// Device summaries
    /// ------------------------------------------------------------

    std::string_view deviceLabel(const Input::Types::DeviceInfo &device) noexcept
    {
        return device.displayName.empty() ? std::string_view{device.name} : std::string_view{device.displayName};
    }

    DeviceDisplayLabels deviceDisplayLabels(const Input::Types::DeviceInfo &device, std::string_view categorySummary) noexcept
    {
        const std::string_view label = deviceLabel(device);
        const std::string_view name = label.empty() ? std::string_view{"Unknown"} : label;
        const std::string_view manufacturer = device.manufacturer;
        const bool includeName = categorySummary.empty() || !isGenericDeviceLabel(name);
        const bool includeManufacturer = !manufacturer.empty() && (!includeName || manufacturer != name);

        return {
            .name = name,
            .manufacturer = manufacturer,
            .includeName = includeName,
            .includeManufacturer = includeManufacturer,
        };
    }

    std::string deviceCategorySummary(const Input::Types::DeviceInfo &device)
    {
        using Category = Input::Types::DeviceCategory;
        constexpr std::array<std::pair<Category, std::string_view>, 7> categoryNames{
            {{Category::Keyboard, "keyboard"},
             {Category::Mouse, "mouse"},
             {Category::Pointer, "pointer"},
             {Category::GameController, "game controller"},
             {Category::TouchSurface, "touch surface"},
             {Category::Sensor, "sensor"},
             {Category::Pen, "pen"}}};

        std::string summary;
        for(const auto &[category, name] : categoryNames)
        {
            if(!Input::Types::hasCategory(device.categories, category))
            {
                continue;
            }

            if(!summary.empty())
            {
                summary.append(", ");
            }
            summary.append(name);
        }
        return summary;
    }

    bool isGenericDeviceLabel(std::string_view label) noexcept
    {
        return label.empty() || label == "Keyboard" || label == "Mouse" || label == "Pointer" || label == "Gamepad" || label == "Game Controller" ||
               label == "Touch Surface" || label == "Sensor" || label == "Pen" || label == "Window Pointer";
    }

    std::string backendSummary(std::span<const Input::Types::SourceInfo> sources)
    {
        std::string summary;
        std::vector<std::string_view> seen;
        seen.reserve(sources.size());
        for(const Input::Types::SourceInfo &source : sources)
        {
            const std::string_view name = source.backendName.empty() ? backend(source.backend) : std::string_view{source.backendName};
            if(std::find(seen.begin(), seen.end(), name) != seen.end())
            {
                continue;
            }

            seen.push_back(name);
            if(!summary.empty())
            {
                summary.append(", ");
            }
            summary.append(name);
        }
        return summary.empty() ? "no backend" : summary;
    }

    std::size_t standardControlCount(const Input::Types::DeviceInfo &device)
    {
        return static_cast<std::size_t>(std::count_if(
            device.elements.begin(),
            device.elements.end(),
            [](const Input::Types::ElementInfo &element)
            {
                return element.identity.standard.has_value() && element.identity.standard->isValid();
            }));
    }

    std::string_view deviceKind(const Input::Types::DeviceInfo &device) noexcept
    {
        using Category = Input::Types::DeviceCategory;
        const unsigned int knownCategories = static_cast<unsigned int>(Input::Types::hasCategory(device.categories, Category::Keyboard)) +
                                             static_cast<unsigned int>(Input::Types::hasCategory(device.categories, Category::Mouse)) +
                                             static_cast<unsigned int>(Input::Types::hasCategory(device.categories, Category::Pointer)) +
                                             static_cast<unsigned int>(Input::Types::hasCategory(device.categories, Category::GameController)) +
                                             static_cast<unsigned int>(Input::Types::hasCategory(device.categories, Category::TouchSurface)) +
                                             static_cast<unsigned int>(Input::Types::hasCategory(device.categories, Category::Sensor)) +
                                             static_cast<unsigned int>(Input::Types::hasCategory(device.categories, Category::Pen));
        if(knownCategories > 1)
        {
            return "composite device";
        }
        if(Input::Types::hasCategory(device.categories, Category::Keyboard))
        {
            return "keyboard";
        }
        if(Input::Types::hasCategory(device.categories, Category::Mouse))
        {
            return "mouse";
        }
        if(Input::Types::hasCategory(device.categories, Category::Pointer))
        {
            return "pointer";
        }
        if(Input::Types::hasCategory(device.categories, Category::GameController))
        {
            return "game controller";
        }
        if(Input::Types::hasCategory(device.categories, Category::TouchSurface))
        {
            return "touch surface";
        }
        if(Input::Types::hasCategory(device.categories, Category::Sensor))
        {
            return "sensor";
        }
        if(Input::Types::hasCategory(device.categories, Category::Pen))
        {
            return "pen";
        }
        return "device";
    }

} // namespace GameWIP::Game::RuntimeDiagnostics::InputEventFormat
