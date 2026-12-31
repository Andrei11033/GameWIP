/// @file frame.cpp
/// @brief Implements coherent Input frame queries.

#include "input/frame.h"

#include "input/internal/control_identity.h"
#include "input/internal/value.h"
#include "input/value.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <new>
#include <tuple>
#include <type_traits>
#include <variant>

namespace GameWIP::Input::Types
{
    namespace
    {
        [[nodiscard]] std::size_t stateIndex(std::span<const ElementState> states, ElementId id) noexcept
        {
            const auto state = std::lower_bound(
                states.begin(),
                states.end(),
                id.slot,
                [](const ElementState &candidate, std::uint32_t slot)
                {
                    return candidate.id.slot < slot;
                });
            if(state == states.end() || state->id != id)
            {
                return states.size();
            }
            return static_cast<std::size_t>(state - states.begin());
        }

        [[nodiscard]] const ControlState *findAggregateControlState(
            std::span<const ControlState> controlStates,
            DeviceId device,
            ControlIdentity identity) noexcept
        {
            const std::optional<ControlIdentity> canonical = Internal::canonicalControlIdentity(identity);
            if(!device.isValid() || !canonical.has_value())
            {
                return nullptr;
            }

            const auto key = Internal::logicalControlKey(device, *canonical);
            const auto state = std::lower_bound(
                controlStates.begin(),
                controlStates.end(),
                key,
                [](const ControlState &candidate, const auto &searchKey)
                {
                    return Internal::logicalControlKey(candidate.device, candidate.identity) < searchKey;
                });
            if(state == controlStates.end() || state->device != device ||
               Internal::controlIdentityKey(state->identity) != Internal::controlIdentityKey(*canonical))
            {
                return nullptr;
            }

            const auto next = std::next(state);
            if(next != controlStates.end() && next->device == device &&
               Internal::controlIdentityKey(next->identity) == Internal::controlIdentityKey(*canonical))
            {
                return nullptr;
            }
            return &*state;
        }

        [[nodiscard]] std::uint32_t aggregateTransitionCount(
            std::span<const Event> events,
            ControlIdentity identity,
            std::optional<DeviceId> device,
            bool active) noexcept
        {
            const std::optional<ControlIdentity> canonical = Internal::canonicalControlIdentity(identity);
            if(!canonical.has_value() || (device.has_value() && !device->isValid()) ||
               (!device.has_value() && canonical->standard.has_value() && isGenericStandardId(*canonical->standard)))
            {
                return 0;
            }

            const Internal::ControlIdentityKey key = Internal::controlIdentityKey(*canonical);
            std::uint32_t count = 0;
            for(const Event &event : events)
            {
                if(event.kind != EventKind::ControlChanged)
                {
                    continue;
                }

                const ControlEvent *transition = std::get_if<ControlEvent>(&event.data);
                if(transition == nullptr || transition->active != active || (device.has_value() && transition->device != *device) ||
                   Internal::controlIdentityKey(transition->identity) != key)
                {
                    continue;
                }

                if(count != std::numeric_limits<std::uint32_t>::max())
                {
                    ++count;
                }
            }
            return count;
        }

        [[nodiscard]] std::optional<Scalar> subtract(const Scalar &current, const Scalar &previous) noexcept
        {
            return std::visit(
                [](const auto &latest, const auto &baseline) -> std::optional<Scalar>
                {
                    using Latest = std::remove_cvref_t<decltype(latest)>;
                    using Baseline = std::remove_cvref_t<decltype(baseline)>;
                    if constexpr(!std::is_same_v<Latest, Baseline>)
                    {
                        return std::nullopt;
                    }
                    else if constexpr(std::is_same_v<Latest, std::int64_t>)
                    {
                        if((baseline > 0 && latest < std::numeric_limits<std::int64_t>::lowest() + baseline) ||
                           (baseline < 0 && latest > std::numeric_limits<std::int64_t>::max() + baseline))
                        {
                            return std::nullopt;
                        }

                        return Scalar{latest - baseline};
                    }
                    else if constexpr(std::is_same_v<Latest, std::uint64_t>)
                    {
                        if(latest >= baseline)
                        {
                            return Scalar{latest - baseline};
                        }

                        const std::uint64_t magnitude = baseline - latest;
                        constexpr std::uint64_t minimumMagnitude = std::uint64_t{1} << 63U;
                        if(magnitude > minimumMagnitude)
                        {
                            return std::nullopt;
                        }

                        if(magnitude == minimumMagnitude)
                        {
                            return Scalar{std::numeric_limits<std::int64_t>::lowest()};
                        }

                        return Scalar{-static_cast<std::int64_t>(magnitude)};
                    }
                    else
                    {
                        const Latest delta = latest - baseline;
                        return std::isfinite(delta) ? std::optional<Scalar>{Scalar{delta}} : std::nullopt;
                    }
                },
                current,
                previous);
        }

        [[nodiscard]] bool nonzero(const Scalar &value) noexcept
        {
            return std::visit(
                [](const auto &component)
                {
                    return component != 0;
                },
                value);
        }

        [[nodiscard]] Scalar zeroLike(const Scalar &value) noexcept
        {
            return std::visit(
                [](const auto &component) -> Scalar
                {
                    using Component = std::remove_cvref_t<decltype(component)>;
                    return Component{};
                },
                value);
        }
    } // namespace

    void Frame::reserveChangeSummaryStorage(std::size_t stateCount, std::size_t componentCount)
    {
        if(stateCount == std::numeric_limits<std::size_t>::max())
        {
            throw std::bad_alloc{};
        }

        componentOffsets_.reserve(stateCount + 1);
        elementChanges_.reserve(stateCount);
        componentChanges_.reserve(componentCount);
    }

    void Frame::buildChangeSummaries(std::span<const ElementState> states, std::span<const Event> events) noexcept
    {
        // Size the storage reserved before capture data is moved.
        std::size_t componentTotal = 0;
        componentOffsets_.resize(states.size() + 1);
        elementChanges_.resize(states.size());

        for(const ElementState &state : states)
        {
            componentTotal += Internal::componentCount(Internal::valueKind(state.value));
        }
        componentChanges_.resize(componentTotal);

        // Prepare per-element component ranges and known zero deltas.
        std::size_t componentOffset = 0;
        for(std::size_t index = 0; index < states.size(); ++index)
        {
            const ElementState &state = states[index];
            const ValueKind kind = Internal::valueKind(state.value);
            const std::size_t componentTotalForState = Internal::componentCount(kind);
            const std::size_t offset = componentOffset;
            componentOffsets_[index] = offset;
            componentOffset += componentTotalForState;
            componentOffsets_[index + 1] = componentOffset;
            elementChanges_[index] = {};

            for(std::size_t componentIndex = 0; componentIndex < componentTotalForState; ++componentIndex)
            {
                ComponentChangeSummary &summary = componentChanges_[offset + componentIndex];
                summary = {};

                if(state.validity != ValueValidity::Valid)
                {
                    continue;
                }

                if(state.reporting == ReportingMode::Relative)
                {
                    const std::optional<Scalar> current = Values::component(state.value, componentIndex);
                    if(current.has_value())
                    {
                        summary.delta = *current;
                        summary.deltaKnown = true;
                    }
                    continue;
                }

                const std::optional<Scalar> current = Values::component(state.value, componentIndex);
                if(current.has_value())
                {
                    summary.delta = zeroLike(*current);
                    summary.deltaKnown = true;
                }
            }
        }

        // Count only value changes present in retained events.
        for(const Event &event : events)
        {
            if(event.kind != EventKind::ElementChanged)
            {
                continue;
            }

            const ElementEvent *elementEvent = std::get_if<ElementEvent>(&event.data);
            if(elementEvent == nullptr || !elementEvent->id.isValid() || elementEvent->id.slot == 0)
            {
                continue;
            }

            const std::size_t stateIndexForEvent = stateIndex(states, elementEvent->id);
            if(stateIndexForEvent == states.size())
            {
                continue;
            }

            const std::size_t stateIndex = stateIndexForEvent;
            const ElementState &state = states[stateIndex];
            const ValueKind kind = Internal::valueKind(state.value);
            const std::size_t componentTotalForState = Internal::componentCount(kind);
            const std::size_t offset = componentOffsets_[stateIndex];
            bool elementChanged = false;

            if(state.reporting == ReportingMode::Absolute)
            {
                for(std::size_t componentIndex = 0; componentIndex < componentTotalForState; ++componentIndex)
                {
                    ComponentChangeSummary &summary = componentChanges_[offset + componentIndex];
                    if(!summary.baselineCaptured)
                    {
                        summary.baselineCaptured = true;
                        const std::optional<Scalar> baseline =
                            elementEvent->previousKnown ? Values::component(elementEvent->previousValue, componentIndex) : std::nullopt;
                        if(baseline.has_value())
                        {
                            summary.delta = *baseline;
                            summary.deltaKnown = true;
                        }
                        else
                        {
                            summary.deltaKnown = false;
                        }
                    }

                    if(!elementEvent->previousKnown)
                    {
                        continue;
                    }

                    const std::optional<Scalar> previous = Values::component(elementEvent->previousValue, componentIndex);
                    const std::optional<Scalar> current = Values::component(elementEvent->value, componentIndex);
                    if(previous.has_value() && current.has_value() && *previous != *current)
                    {
                        ++summary.changeCount;
                        elementChanged = true;
                    }
                }

                if(elementEvent->previousKnown && elementEvent->value != elementEvent->previousValue)
                {
                    elementChanged = true;
                }
            }
            else
            {
                if(kind == ValueKind::Boolean)
                {
                    elementChanged = elementEvent->previousKnown && elementEvent->value != elementEvent->previousValue;
                }
                else
                {
                    const Value zero = Internal::zeroValue(kind);
                    elementChanged = elementEvent->value != zero;

                    for(std::size_t componentIndex = 0; componentIndex < componentTotalForState; ++componentIndex)
                    {
                        ComponentChangeSummary &summary = componentChanges_[offset + componentIndex];
                        const std::optional<Scalar> delta = Values::component(elementEvent->value, componentIndex);
                        if(delta.has_value() && nonzero(*delta))
                        {
                            ++summary.changeCount;
                        }
                    }
                }
            }

            if(elementChanged)
            {
                ++elementChanges_[stateIndex].changeCount;
            }
        }

        // Resolve absolute differences against the captured state.
        for(std::size_t index = 0; index < states.size(); ++index)
        {
            const ElementState &state = states[index];
            const std::size_t componentTotalForState = Internal::componentCount(Internal::valueKind(state.value));
            const std::size_t offset = componentOffsets_[index];

            for(std::size_t componentIndex = 0; componentIndex < componentTotalForState; ++componentIndex)
            {
                ComponentChangeSummary &summary = componentChanges_[offset + componentIndex];
                if(state.validity != ValueValidity::Valid)
                {
                    summary.deltaKnown = false;
                    continue;
                }

                const std::optional<Scalar> current = Values::component(state.value, componentIndex);
                if(!current.has_value())
                {
                    summary.deltaKnown = false;
                    continue;
                }

                if(state.reporting == ReportingMode::Relative)
                {
                    summary.delta = *current;
                    summary.deltaKnown = true;
                }
                else if(summary.baselineCaptured && summary.deltaKnown)
                {
                    const std::optional<Scalar> delta = subtract(*current, summary.delta);
                    if(delta.has_value())
                    {
                        summary.delta = *delta;
                    }
                    else
                    {
                        summary.deltaKnown = false;
                    }
                }
            }
        }
    }

    const ElementState *Frame::state(ElementId id) const noexcept
    {
        if(!id.isValid() || id.slot == 0)
        {
            return nullptr;
        }

        const std::size_t index = stateIndex(states_, id);
        return index < states_.size() ? &states_[index] : nullptr;
    }

    const DeviceState *Frame::findDeviceState(DeviceId id) const noexcept
    {
        if(!id.isValid())
        {
            return nullptr;
        }

        const auto device = std::find_if(
            deviceStates_.begin(),
            deviceStates_.end(),
            [id](const DeviceState &candidate)
            {
                return candidate.id == id;
            });
        return device == deviceStates_.end() ? nullptr : &*device;
    }

    const ControlState *Frame::findControlState(DeviceId device, ControlIdentity identity) const noexcept
    {
        return findAggregateControlState(controlStates_, device, identity);
    }

    const Value *Frame::value(ElementId id) const noexcept
    {
        const ElementState *current = state(id);
        return current == nullptr ? nullptr : &current->value;
    }

    std::optional<Scalar> Frame::component(ComponentId id) const noexcept
    {
        const Value *current = value(id.element);
        return current == nullptr ? std::nullopt : Values::component(*current, id.index);
    }

    bool Frame::wasChanged(ElementId id) const noexcept
    {
        return changeCount(id) != 0;
    }

    std::uint32_t Frame::changeCount(ElementId id) const noexcept
    {
        const std::size_t index = stateIndex(states_, id);
        if(index == states_.size())
        {
            return 0;
        }

        return index < elementChanges_.size() ? elementChanges_[index].changeCount : 0;
    }

    bool Frame::wasChanged(ComponentId id) const noexcept
    {
        return changeCount(id) != 0;
    }

    std::uint32_t Frame::changeCount(ComponentId id) const noexcept
    {
        const ComponentChangeSummary *summary = componentChange(id);
        return summary == nullptr ? 0 : summary->changeCount;
    }

    std::optional<Scalar> Frame::componentDelta(ComponentId id) const noexcept
    {
        const ComponentChangeSummary *summary = componentChange(id);
        return summary == nullptr || !summary->deltaKnown ? std::nullopt : std::optional<Scalar>{summary->delta};
    }

    const Frame::ComponentChangeSummary *Frame::componentChange(ComponentId id) const noexcept
    {
        const std::size_t stateIndexForElement = stateIndex(states_, id.element);
        if(stateIndexForElement == states_.size() || stateIndexForElement + 1 >= componentOffsets_.size())
        {
            return nullptr;
        }

        const std::size_t offset = componentOffsets_[stateIndexForElement];
        const std::size_t end = componentOffsets_[stateIndexForElement + 1];
        if(id.index >= end - offset)
        {
            return nullptr;
        }

        return &componentChanges_[offset + id.index];
    }

    bool Frame::isDown(ElementId id) const noexcept
    {
        const ElementState *current = state(id);
        if(current == nullptr || current->validity != ValueValidity::Valid || current->reporting != ReportingMode::Absolute)
        {
            return false;
        }

        const bool *pressed = std::get_if<bool>(&current->value);
        return pressed != nullptr && *pressed;
    }

    bool Frame::isDown(StandardId control) const noexcept
    {
        return isDown(ControlIdentity{.standard = control});
    }

    bool Frame::isDown(ControlIdentity identity) const noexcept
    {
        const std::optional<ControlIdentity> canonical = Internal::canonicalControlIdentity(identity);
        if(!canonical.has_value() || (canonical->standard.has_value() && isGenericStandardId(*canonical->standard)))
        {
            return false;
        }

        const Internal::ControlIdentityKey key = Internal::controlIdentityKey(*canonical);
        return std::any_of(
            controlStates_.begin(),
            controlStates_.end(),
            [&key](const ControlState &state)
            {
                return Internal::controlIdentityKey(state.identity) == key && state.active;
            });
    }

    bool Frame::isDown(DeviceId device, StandardId control) const noexcept
    {
        return isDown(device, ControlIdentity{.standard = control});
    }

    bool Frame::isDown(DeviceId device, ControlIdentity identity) const noexcept
    {
        const ControlState *state = findControlState(device, identity);
        return state != nullptr && state->active;
    }

    bool Frame::wasPressed(ElementId id) const noexcept
    {
        return pressCount(id) != 0;
    }

    bool Frame::wasPressed(StandardId control) const noexcept
    {
        return wasPressed(ControlIdentity{.standard = control});
    }

    bool Frame::wasPressed(ControlIdentity identity) const noexcept
    {
        return pressCount(identity) != 0;
    }

    bool Frame::wasPressed(DeviceId device, StandardId control) const noexcept
    {
        return wasPressed(device, ControlIdentity{.standard = control});
    }

    bool Frame::wasPressed(DeviceId device, ControlIdentity identity) const noexcept
    {
        return pressCount(device, identity) != 0;
    }

    bool Frame::wasReleased(ElementId id) const noexcept
    {
        return releaseCount(id) != 0;
    }

    bool Frame::wasReleased(StandardId control) const noexcept
    {
        return wasReleased(ControlIdentity{.standard = control});
    }

    bool Frame::wasReleased(ControlIdentity identity) const noexcept
    {
        return releaseCount(identity) != 0;
    }

    bool Frame::wasReleased(DeviceId device, StandardId control) const noexcept
    {
        return wasReleased(device, ControlIdentity{.standard = control});
    }

    bool Frame::wasReleased(DeviceId device, ControlIdentity identity) const noexcept
    {
        return releaseCount(device, identity) != 0;
    }

    std::uint32_t Frame::pressCount(ElementId id) const noexcept
    {
        const ElementState *current = state(id);
        return current == nullptr ? 0 : current->becameTrueCount;
    }

    std::uint32_t Frame::pressCount(StandardId control) const noexcept
    {
        return pressCount(ControlIdentity{.standard = control});
    }

    std::uint32_t Frame::pressCount(ControlIdentity identity) const noexcept
    {
        return aggregateTransitionCount(events_, identity, std::nullopt, true);
    }

    std::uint32_t Frame::pressCount(DeviceId device, StandardId control) const noexcept
    {
        return pressCount(device, ControlIdentity{.standard = control});
    }

    std::uint32_t Frame::pressCount(DeviceId device, ControlIdentity identity) const noexcept
    {
        return aggregateTransitionCount(events_, identity, device, true);
    }

    std::uint32_t Frame::releaseCount(ElementId id) const noexcept
    {
        const ElementState *current = state(id);
        return current == nullptr ? 0 : current->becameFalseCount;
    }

    std::uint32_t Frame::releaseCount(StandardId control) const noexcept
    {
        return releaseCount(ControlIdentity{.standard = control});
    }

    std::uint32_t Frame::releaseCount(ControlIdentity identity) const noexcept
    {
        return aggregateTransitionCount(events_, identity, std::nullopt, false);
    }

    std::uint32_t Frame::releaseCount(DeviceId device, StandardId control) const noexcept
    {
        return releaseCount(device, ControlIdentity{.standard = control});
    }

    std::uint32_t Frame::releaseCount(DeviceId device, ControlIdentity identity) const noexcept
    {
        return aggregateTransitionCount(events_, identity, device, false);
    }
} // namespace GameWIP::Input::Types
