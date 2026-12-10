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

    } // namespace

    OperationResult DigitizerDecoder::updateObservations(
        std::span<const ObservationView> observations,
        DecoderWriter &writer,
        bool immediate)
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

            if(observation.kind == ObservationKind::Invalidated)
            {
                field->known = false;
            }
            else
            {
                field->value = observation.value;
                field->timestamp = observation.timestamp;
                field->known = true;

                if(!immediate && field->reporting == Types::ReportingMode::Relative)
                {
                    if(sourceOutputApplies(*source, *field))
                    {
                        if(const std::optional<SourceOutputKind> kind = sourceOutputKind(field->kind); kind.has_value())
                        {
                            const auto reported = writer.report(
                                source->source,
                                sourceOutputKey(field->identity),
                                observation.value,
                                observation.timestamp);
                            if(!reported.ok())
                            {
                                return OperationResult::failure(reported.status());
                            }
                        }
                    }
                    else if(isContactField(field->kind))
                    {
                        const ContactKey outputContactKey{field->identity.collection, field->identity.component};
                        if(hasContactMarker(*source, outputContactKey))
                        {
                            ContactState contactState{};
                            contactState.key = outputContactKey;
                            for(std::size_t index = 0; index < static_cast<std::size_t>(OutputKind::Count); ++index)
                            {
                                const OutputKind output = static_cast<OutputKind>(index);
                                if(output == OutputKind::Active || output == OutputKind::Position ||
                                   fieldForOutput(*source, contactState, output) != field)
                                {
                                    continue;
                                }

                                const auto reported = writer.report(
                                    source->source,
                                    contactKey(outputContactKey, output),
                                    observation.value,
                                    observation.timestamp);
                                if(!reported.ok())
                                {
                                    return OperationResult::failure(reported.status());
                                }
                                break;
                            }
                        }
                    }
                }
            }

            if(SourceOutputState *output = findSourceOutput(*source, observation.element); output != nullptr)
            {
                output->valueDirty = true;
            }
            if(contact != nullptr)
            {
                contact->valueDirty = true;
            }
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::publishSourceValues(SourceState &source, DecoderWriter &writer, bool immediate)
    {
        for(SourceOutputState &output : source.outputs)
        {
            if(!output.output.registered || !output.valueDirty)
            {
                continue;
            }

            const FieldState *field = findField(source, output.element);
            if(field == nullptr || !field->known)
            {
                if(immediate && output.output.known)
                {
                    continue;
                }
                if(output.output.known && !immediate)
                {
                    const Types::Timestamp timestamp = field == nullptr ? Types::Timestamp{} : field->timestamp;
                    const auto invalidated = writer.invalidate(source.source, sourceOutputKey(output.identity), timestamp);
                    if(!invalidated.ok())
                    {
                        return OperationResult::failure(invalidated.status());
                    }
                    output.output.known = false;
                    output.output.lastValue = {};
                }
                output.valueDirty = false;
                continue;
            }

            if(output.output.reporting != Types::ReportingMode::Relative && output.output.known && output.output.lastValue == field->value)
            {
                output.valueDirty = false;
                continue;
            }

            if(output.output.reporting == Types::ReportingMode::Relative)
            {
                output.output.lastValue = field->value;
                output.output.known = true;
                output.valueDirty = false;
                continue;
            }

            if(immediate)
            {
                continue;
            }

            const auto reported = writer.report(source.source, sourceOutputKey(output.identity), field->value, field->timestamp);
            if(!reported.ok())
            {
                return OperationResult::failure(reported.status());
            }
            output.output.lastValue = field->value;
            output.output.known = true;
            output.valueDirty = false;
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

            if(output.reporting == Types::ReportingMode::Relative)
            {
                output.lastValue = *current;
                output.known = true;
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
