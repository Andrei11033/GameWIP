/// @file lookup.cpp
/// @brief Looks up names in the checked-in HID Usage Tables data.

#include "hid/usage.h"

#include "hid/internal/usage_data.h"

#include <algorithm>

namespace GameWIP::HID
{
    /// ------------------------------------------------------------
    /// Usage name lookup
    /// ------------------------------------------------------------

    UsageInfo usageInfo(Types::Usage usage) noexcept
    {
        UsageInfo result{};

        // Resolve the usage page.
        const auto pages = Internal::usagePageNames();
        const auto page = std::lower_bound(
            pages.begin(),
            pages.end(),
            usage.page,
            [](const Internal::UsagePageName &entry, std::uint16_t value)
            {
                return entry.page < value;
            });
        if(page == pages.end() || page->page != usage.page)
        {
            return result;
        }
        result.pageName = page->name;

        // Find an explicit usage name.
        const auto names = Internal::usageNames();
        const auto entry = std::lower_bound(
            names.begin(),
            names.end(),
            usage,
            [](const Internal::UsageEntryName &candidate, Types::Usage value)
            {
                return candidate.page < value.page || (candidate.page == value.page && candidate.usage < value.id);
            });
        if(entry != names.end() && entry->page == usage.page && entry->usage == usage.id)
        {
            result.name = entry->name;
            return result;
        }

        // Use the generated prefix for a known range.
        const auto generators = Internal::usageGeneratorNames();
        const auto generator = std::find_if(
            generators.begin(),
            generators.end(),
            [usage](const Internal::UsageGeneratorName &candidate)
            {
                return candidate.page == usage.page && usage.id >= candidate.first && usage.id <= candidate.last;
            });
        if(generator != generators.end())
        {
            result.generatedPrefix = generator->prefix;
        }
        return result;
    }

    std::string_view usagePageName(std::uint16_t page) noexcept
    {
        const auto pages = Internal::usagePageNames();
        const auto entry = std::lower_bound(
            pages.begin(),
            pages.end(),
            page,
            [](const Internal::UsagePageName &candidate, std::uint16_t value)
            {
                return candidate.page < value;
            });
        return entry != pages.end() && entry->page == page ? entry->name : std::string_view{};
    }
} // namespace GameWIP::HID
