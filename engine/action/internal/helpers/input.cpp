/// @file input.cpp
/// @brief Matches Action selectors against Input descriptors and events.

#include "action/internal/helpers/action_helpers.h"

#include "input/query.h"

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
        return std::visit(
            [index](const auto &sample) -> std::optional<double>
            {
                using Sample = std::decay_t<decltype(sample)>;
                if constexpr(
                    std::is_same_v<Sample, std::int64_t> || std::is_same_v<Sample, std::uint64_t> || std::is_same_v<Sample, float> ||
                    std::is_same_v<Sample, double>)
                {
                    return index == 0 ? std::optional<double>{static_cast<double>(sample)} : std::nullopt;
                }
                else if constexpr(
                    std::is_same_v<Sample, Input::Types::Vector2I64> || std::is_same_v<Sample, Input::Types::Vector2U64> ||
                    std::is_same_v<Sample, Input::Types::Vector2F32> || std::is_same_v<Sample, Input::Types::Vector2F64>)
                {
                    if(index == 0)
                    {
                        return static_cast<double>(sample.x);
                    }
                    return index == 1 ? std::optional<double>{static_cast<double>(sample.y)} : std::nullopt;
                }
                else if constexpr(
                    std::is_same_v<Sample, Input::Types::Vector3I64> || std::is_same_v<Sample, Input::Types::Vector3U64> ||
                    std::is_same_v<Sample, Input::Types::Vector3F32> || std::is_same_v<Sample, Input::Types::Vector3F64>)
                {
                    if(index == 0)
                    {
                        return static_cast<double>(sample.x);
                    }
                    if(index == 1)
                    {
                        return static_cast<double>(sample.y);
                    }
                    return index == 2 ? std::optional<double>{static_cast<double>(sample.z)} : std::nullopt;
                }
                else if constexpr(std::is_same_v<Sample, Input::Types::QuaternionF32> || std::is_same_v<Sample, Input::Types::QuaternionF64>)
                {
                    switch(index)
                    {
                    case 0:
                        return static_cast<double>(sample.x);
                    case 1:
                        return static_cast<double>(sample.y);
                    case 2:
                        return static_cast<double>(sample.z);
                    case 3:
                        return static_cast<double>(sample.w);
                    default:
                        return std::nullopt;
                    }
                }
                else if constexpr(std::is_same_v<Sample, Input::Types::Spatial>)
                {
                    if(index < 3 && sample.positionValid)
                    {
                        switch(index)
                        {
                        case 0:
                            return sample.position.x;
                        case 1:
                            return sample.position.y;
                        default:
                            return sample.position.z;
                        }
                    }
                    if(index >= 3 && index < 7 && sample.orientationValid)
                    {
                        switch(index - 3)
                        {
                        case 0:
                            return sample.orientation.x;
                        case 1:
                            return sample.orientation.y;
                        case 2:
                            return sample.orientation.z;
                        default:
                            return sample.orientation.w;
                        }
                    }
                    return std::nullopt;
                }
                else
                {
                    return std::nullopt;
                }
            },
            value);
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
