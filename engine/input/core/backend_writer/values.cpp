/// @file values.cpp
/// @brief Publishes backend values through portable Input state.

#include "input/internal/backend_writer.h"
#include "input/internal/system_state.h"
#include "input/internal/value.h"

#include <utility>
#include <variant>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;

        [[nodiscard]] Types::Value zeroFor(const Types::ElementInfo &element) noexcept
        {
            return zeroValue(element.kind);
        }

        void appendElementEvent(
            SystemState &state,
            Types::ElementId id,
            const Types::Value &value,
            const Types::Value &previous,
            bool previousKnown,
            Types::EventCause cause,
            Types::Timestamp timestamp,
            Types::EventKind kind = Types::EventKind::ElementChanged) noexcept
        {
            Types::Event event{
                .timestamp = timestamp,
                .kind = kind,
                .cause = cause,
                .data =
                    Types::ElementEvent{
                        .id = id,
                        .value = value,
                        .previousValue = previous,
                        .previousKnown = previousKnown,
                    },
            };
            if(state.isElementSuppressed(id))
            {
                state.appendDecoderEvent(std::move(event));
            }
            else
            {
                state.appendEvent(std::move(event));
            }
        }
    } // namespace

    Status BackendWriter::report(
        Types::ElementId id,
        const Types::Value &value,
        bool relative,
        Types::Timestamp timestamp,
        Types::EventCause cause,
        bool publishRepeated) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        id = state_->resolveElementId(id);

        Types::ElementInfo *element = state_->findElement(id);
        const std::size_t stateIndex = state_->findStateIndex(id);
        if(element == nullptr || stateIndex == state_->states.size())
        {
            state_->recordInvalidReport(
                StatusCode::NotFound,
                "Value report references an unknown element.",
                std::nullopt,
                id.device.isValid() ? std::optional<Types::DeviceId>{id.device} : std::nullopt);
            return Status(StatusCode::NotFound);
        }

        const bool suppressed = state_->isElementSuppressed(id);
        const bool decoderObservesSuppressed = suppressed && state_->decoders != nullptr && state_->decoders->observesSuppressedElement(*state_, id);
        if(suppressed && !decoderObservesSuppressed)
        {
            return {};
        }

        if(valueKind(value) != element->kind)
        {
            state_->recordInvalidReport(
                StatusCode::InvalidArgument,
                "Value kind does not match the element descriptor.",
                element->authoritativeBackend,
                id.device);
            return Status(StatusCode::InvalidArgument);
        }

        if(relative != (element->reporting == Types::ReportingMode::Relative))
        {
            state_->recordInvalidReport(
                StatusCode::InvalidArgument,
                "Reporting mode does not match the element descriptor.",
                element->authoritativeBackend,
                id.device);
            return Status(StatusCode::InvalidArgument);
        }

        Types::ElementState &elementState = state_->states[stateIndex];
        elementState.surface = state_->activeSurface;

        // Relative Boolean reports are edge samples, not numeric deltas.
        const bool relativeBoolean = relative && element->kind == Types::ValueKind::Boolean;

        // Build the next absolute state, accumulated relative value, or Boolean edge sample.
        const bool previousKnown = elementState.validity == Types::ValueValidity::Valid;
        const Types::Value previous = elementState.value;
        Types::Value next = value;

        if(relative && !relativeBoolean)
        {
            next = previousKnown ? previous : zeroFor(*element);
            if(!addRelative(next, value))
            {
                state_->recordInvalidReport(
                    StatusCode::InvalidArgument,
                    "Relative value could not be accumulated in the element value type.",
                    element->authoritativeBackend,
                    id.device);
                elementState.validity = Types::ValueValidity::Stale;
                return Status(StatusCode::InvalidArgument);
            }
        }

        if(relativeBoolean && previousKnown && previous == next)
        {
            ++elementState.repeatCount;
            elementState.lastObservation =
                timestamp.receivedAt == Types::Clock::time_point{} ? Types::Timestamp{.receivedAt = Types::Clock::now()} : timestamp;
            if(publishRepeated)
            {
                appendElementEvent(*state_, id, next, previous, true, cause, elementState.lastObservation, Types::EventKind::ElementRepeated);
            }
            return {};
        }

        if(previousKnown && !relative && previous == next && !publishRepeated)
        {
            ++elementState.repeatCount;
            elementState.lastObservation =
                timestamp.receivedAt == Types::Clock::time_point{} ? Types::Timestamp{.receivedAt = Types::Clock::now()} : timestamp;
            if(decoderObservesSuppressed)
            {
                appendElementEvent(*state_, id, next, previous, true, cause, elementState.lastObservation, Types::EventKind::ElementRepeated);
            }
            return {};
        }

        // Update transition state and publish the observation.
        if(const bool *nextBool = std::get_if<bool>(&next); nextBool != nullptr)
        {
            const bool *previousBool = previousKnown ? std::get_if<bool>(&previous) : nullptr;
            if(*nextBool && (previousBool != nullptr ? !*previousBool : !relativeBoolean))
            {
                ++elementState.becameTrueCount;
            }
            else if(previousBool != nullptr && *previousBool && !*nextBool)
            {
                ++elementState.becameFalseCount;
            }
        }

        elementState.value = next;
        elementState.validity = Types::ValueValidity::Valid;
        elementState.lastObservation =
            timestamp.receivedAt == Types::Clock::time_point{} ? Types::Timestamp{.receivedAt = Types::Clock::now()} : timestamp;
        appendElementEvent(*state_, id, relative ? value : next, previous, previousKnown, cause, elementState.lastObservation);
        return {};
    }

    Status BackendWriter::invalidate(Types::ElementId id, Types::Timestamp timestamp, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        id = state_->resolveElementId(id);
        Types::ElementInfo *element = state_->findElement(id);
        const std::size_t stateIndex = state_->findStateIndex(id);
        if(element == nullptr || stateIndex == state_->states.size())
        {
            state_->recordInvalidReport(
                StatusCode::NotFound,
                "Invalidation references an unknown element.",
                std::nullopt,
                id.device.isValid() ? std::optional<Types::DeviceId>{id.device} : std::nullopt);
            return Status(StatusCode::NotFound);
        }

        const bool suppressed = state_->isElementSuppressed(id);
        const bool decoderObservesSuppressed = suppressed && state_->decoders != nullptr && state_->decoders->observesSuppressedElement(*state_, id);
        if(suppressed && !decoderObservesSuppressed)
        {
            return {};
        }

        Types::ElementState &elementState = state_->states[stateIndex];
        elementState.surface = state_->activeSurface;
        const bool previousKnown = elementState.validity == Types::ValueValidity::Valid;
        elementState.lastObservation =
            timestamp.receivedAt == Types::Clock::time_point{} ? Types::Timestamp{.receivedAt = Types::Clock::now()} : timestamp;
        if(elementState.validity == Types::ValueValidity::Unavailable)
        {
            return {};
        }

        elementState.validity = Types::ValueValidity::Unavailable;
        appendElementEvent(
            *state_,
            id,
            elementState.value,
            elementState.value,
            previousKnown,
            cause,
            elementState.lastObservation,
            Types::EventKind::ElementInvalidated);
        return {};
    }
} // namespace GameWIP::Input::Internal
