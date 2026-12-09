/// @file decoder_values.cpp
/// @brief Tracks HID Digitizer values and publishes contact observations.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <variant>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    namespace
    {
        [[nodiscard]] std::optional<double> exactDouble(const Types::Value &value) noexcept
        {
            return std::visit(
                [](const auto current) -> std::optional<double>
                {
                    using ValueType = std::decay_t<decltype(current)>;
                    if constexpr(std::is_same_v<ValueType, std::int64_t> || std::is_same_v<ValueType, std::uint64_t>)
                    {
                        constexpr long double kLargestExactInteger = 9'007'199'254'740'992.0L;
                        const long double converted = static_cast<long double>(current);
                        if(converted < -kLargestExactInteger || converted > kLargestExactInteger)
                        {
                            return std::nullopt;
                        }
                        return static_cast<double>(current);
                    }
                    else if constexpr(std::is_same_v<ValueType, float> || std::is_same_v<ValueType, double>)
                    {
                        return std::isfinite(current) ? std::optional<double>{static_cast<double>(current)} : std::nullopt;
                    }
                    else
                    {
                        return std::nullopt;
                    }
                },
                value);
        }

        [[nodiscard]] std::optional<Types::Value> positionValue(const FieldState *x, const FieldState *y) noexcept
        {
            if(x == nullptr || y == nullptr || !x->known || !y->known)
            {
                return std::nullopt;
            }

            const std::int64_t *signedX = std::get_if<std::int64_t>(&x->value);
            const std::int64_t *signedY = std::get_if<std::int64_t>(&y->value);
            if(signedX != nullptr && signedY != nullptr)
            {
                return Types::Value{Types::Vector2I64{*signedX, *signedY}};
            }

            const std::uint64_t *unsignedX = std::get_if<std::uint64_t>(&x->value);
            const std::uint64_t *unsignedY = std::get_if<std::uint64_t>(&y->value);
            if(unsignedX != nullptr && unsignedY != nullptr)
            {
                return Types::Value{Types::Vector2U64{*unsignedX, *unsignedY}};
            }

            const std::optional<double> xValue = exactDouble(x->value);
            const std::optional<double> yValue = exactDouble(y->value);
            if(!xValue.has_value() || !yValue.has_value())
            {
                return std::nullopt;
            }
            return Types::Value{Types::Vector2F64{*xValue, *yValue}};
        }

        [[nodiscard]] const FieldState *fieldForOutput(const SourceState &source, const ContactState &contact, OutputKind output) noexcept
        {
            switch(output)
            {
            case OutputKind::Active:
            {
                const FieldState *tipSwitch = selectField(source, contact.key, FieldKind::TipSwitch);
                if(tipSwitch != nullptr && tipSwitch->valueKind == Types::ValueKind::Boolean &&
                   tipSwitch->reporting == Types::ReportingMode::Absolute)
                {
                    return tipSwitch;
                }
                const FieldState *inRange = selectField(source, contact.key, FieldKind::InRange);
                return inRange != nullptr && inRange->valueKind == Types::ValueKind::Boolean && inRange->reporting == Types::ReportingMode::Absolute
                           ? inRange
                           : nullptr;
            }
            case OutputKind::InRange:
                return selectField(source, contact.key, FieldKind::InRange);
            case OutputKind::Confidence:
                return selectField(source, contact.key, FieldKind::Confidence);
            case OutputKind::ContactIdentifier:
                return selectField(source, contact.key, FieldKind::ContactIdentifier);
            case OutputKind::Position:
                return nullptr;
            case OutputKind::Pressure:
                return selectField(source, contact.key, FieldKind::Pressure);
            case OutputKind::Width:
                return selectField(source, contact.key, FieldKind::Width);
            case OutputKind::Height:
                return selectField(source, contact.key, FieldKind::Height);
            case OutputKind::Count:
                return nullptr;
            }
            return nullptr;
        }
    } // namespace

    OperationResult DigitizerDecoder::updateObservations(std::span<const ObservationView> observations)
    {
        for(const ObservationView &observation : observations)
        {
            SourceState *source = findSource(observation.element.source);
            if(source == nullptr)
            {
                continue;
            }

            FieldState *field = findField(*source, observation.element);
            if(field == nullptr)
            {
                continue;
            }

            const ContactKey key{field->identity.collection, field->identity.component};
            ContactState *contact = findContact(*source, key);
            if(contact == nullptr)
            {
                continue;
            }

            if(observation.kind == ObservationKind::Invalidated)
            {
                field->known = false;
            }
            else
            {
                field->value = observation.value;
                field->timestamp = observation.timestamp;
                field->known = true;
            }
            contact->valueDirty = true;
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::publishContactValues(SourceState &source, ContactState &contact, DecoderWriter &writer, bool immediate)
    {
        for(std::size_t index = 0; index < contact.outputs.size(); ++index)
        {
            OutputState &output = contact.outputs[index];
            if(!output.registered)
            {
                continue;
            }

            const OutputKind kind = static_cast<OutputKind>(index);
            const FieldState *field = fieldForOutput(source, contact, kind);
            std::optional<Types::Value> current{};
            Types::Timestamp timestamp{};
            if(kind == OutputKind::Position)
            {
                const FieldState *x = selectField(source, contact.key, FieldKind::X);
                const FieldState *y = selectField(source, contact.key, FieldKind::Y);
                current = positionValue(x, y);
                if(x != nullptr && y != nullptr)
                {
                    timestamp = x->timestamp.receivedAt < y->timestamp.receivedAt ? y->timestamp : x->timestamp;
                }
            }
            else if(field != nullptr && field->known)
            {
                current = field->value;
                timestamp = field->timestamp;
            }

            if(!current.has_value())
            {
                if(output.known && !immediate)
                {
                    const auto invalidated = writer.invalidate(source.source, contactKey(contact.key, kind), timestamp);
                    if(!invalidated.ok())
                    {
                        return OperationResult::failure(invalidated.status());
                    }
                    output.known = false;
                    output.lastValue = {};
                }
                continue;
            }

            if(output.reporting != Types::ReportingMode::Relative && output.known && output.lastValue == *current)
            {
                continue;
            }

            if(immediate)
            {
                continue;
            }

            const auto reported = writer.report(source.source, contactKey(contact.key, kind), *current, timestamp);
            if(!reported.ok())
            {
                return OperationResult::failure(reported.status());
            }
            output.lastValue = *current;
            output.known = true;
        }

        contact.valueDirty = false;
        return OperationResult::success();
    }
} // namespace GameWIP::Input::Extensions::Digitizer::Internal
