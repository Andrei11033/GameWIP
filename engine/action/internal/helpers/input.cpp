/// @file input.cpp
/// @brief Matches Action selectors against Input descriptors and events.

#include "action/internal/helpers/action_helpers.h"

#include "input/query.h"
#include "input/value.h"

#include <algorithm>
#include <type_traits>

namespace GameWIP::Action::Internal::Helpers
{
    // ------------------------------------------------------------
    // Translate selectors and match Input descriptors
    // ------------------------------------------------------------

    Input::Types::DeviceSelector inputSelector(const Types::Binding::DeviceSelector &selector) noexcept
    {
        return {
            .persistentKey = selector.persistentKey.has_value() ? std::optional<std::string_view>{*selector.persistentKey} : std::nullopt,
            .origin = selector.origin,
            .vendorId = selector.vendorId,
            .productId = selector.productId,
            .categories = selector.categories,
        };
    }

    Input::Types::ElementSelector inputSelector(const Types::Binding::ElementSelector &selector) noexcept
    {
        return {
            .persistentKey = selector.persistentKey.has_value() ? std::optional<std::string_view>{*selector.persistentKey} : std::nullopt,
            .standard = selector.standard,
            .hid = selector.hid,
            .kind = selector.valueKind,
            .reporting = selector.reporting,
            .controlKind = selector.controlKind,
        };
    }

    bool matches(
        const Input::Types::DeviceInfo &device,
        const Input::Types::ElementInfo &element,
        const Types::Binding::ControlSelector &selector) noexcept
    {
        return Input::Query::matches(device, inputSelector(selector.device)) && Input::Query::matches(element, inputSelector(selector.element));
    }

    // ------------------------------------------------------------
    // Resolve Input identities and values
    // ------------------------------------------------------------

    bool sameIdentity(Input::Types::ControlIdentity left, Input::Types::ControlIdentity right) noexcept
    {
        if(left.standard.has_value() && right.standard.has_value())
        {
            if(left.standard != right.standard)
            {
                return false;
            }

            if(!Input::Types::isGenericStandardId(*left.standard))
            {
                return true;
            }
            if(left.hid.has_value() && right.hid.has_value())
            {
                return left.hid == right.hid;
            }
            return true;
        }
        if(left.hid.has_value() && right.hid.has_value())
        {
            return left.hid == right.hid;
        }
        return false;
    }

    const Input::Types::ElementInfo *findEventElement(
        const Input::Types::Event &event,
        std::span<const Input::Types::DeviceInfo> devices,
        Input::Types::DeviceId &deviceId) noexcept
    {
        if(const auto *elementEvent = std::get_if<Input::Types::ElementEvent>(&event.data); elementEvent != nullptr)
        {
            deviceId = elementEvent->id.device;
            return Input::Query::findElement(devices, elementEvent->id);
        }

        Input::Types::ControlIdentity identity{};
        if(const auto *controlEvent = std::get_if<Input::Types::ControlEvent>(&event.data); controlEvent != nullptr)
        {
            deviceId = controlEvent->device;
            identity = controlEvent->identity;
        }
        else if(const auto *valueEvent = std::get_if<Input::Types::ControlValueEvent>(&event.data); valueEvent != nullptr)
        {
            deviceId = valueEvent->device;
            identity = valueEvent->identity;
        }
        else
        {
            return nullptr;
        }

        const Input::Types::DeviceInfo *device = Input::Query::findDevice(devices, deviceId);
        if(device == nullptr)
        {
            return nullptr;
        }

        const auto element = std::find_if(
            device->elements.begin(),
            device->elements.end(),
            [identity](const Input::Types::ElementInfo &candidate)
            {
                return sameIdentity(identity, candidate.identity);
            });
        return element == device->elements.end() ? nullptr : &*element;
    }

    std::optional<double> numericComponent(const Input::Types::Value &value, std::uint8_t index) noexcept
    {
        const auto component = Input::Values::component(value, index);
        if(!component.has_value())
        {
            return std::nullopt;
        }
        return std::visit(
            [](const auto sample)
            {
                return static_cast<double>(sample);
            },
            *component);
    }

    // ------------------------------------------------------------
    // Inspect binding sources
    // ------------------------------------------------------------

    const Types::Binding::ControlSelector *selectorAt(const Types::Binding::Source &source, std::size_t index) noexcept
    {
        return std::visit(
            [index](const auto &value) -> const Types::Binding::ControlSelector *
            {
                using Source = std::decay_t<decltype(value)>;
                if constexpr(std::is_same_v<Source, Types::Binding::Chord>)
                {
                    return index < value.controls.size() ? &value.controls[index] : nullptr;
                }
                else if constexpr(std::is_same_v<Source, Types::Binding::Threshold> || std::is_same_v<Source, Types::Binding::Value>)
                {
                    return index == 0 ? &value.control : nullptr;
                }
                else
                {
                    return nullptr;
                }
            },
            source);
    }

    std::size_t selectorCount(const Types::Binding::Source &source) noexcept
    {
        return std::visit(
            [](const auto &value) -> std::size_t
            {
                using Source = std::decay_t<decltype(value)>;
                if constexpr(std::is_same_v<Source, Types::Binding::Chord>)
                {
                    return value.controls.size();
                }
                else if constexpr(std::is_same_v<Source, Types::Binding::Threshold> || std::is_same_v<Source, Types::Binding::Value>)
                {
                    return 1;
                }
                return 0;
            },
            source);
    }

    Types::Binding::Gesture gesture(const Types::Binding::Source &source) noexcept
    {
        return std::visit(
            [](const auto &value) -> Types::Binding::Gesture
            {
                using Source = std::decay_t<decltype(value)>;
                if constexpr(std::is_same_v<Source, Types::Binding::Chord> || std::is_same_v<Source, Types::Binding::Threshold>)
                {
                    return value.gesture;
                }
                return Types::Binding::Press{};
            },
            source);
    }
} // namespace GameWIP::Action::Internal::Helpers
