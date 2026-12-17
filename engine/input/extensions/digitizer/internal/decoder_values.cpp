/// @file decoder_values.cpp
/// @brief Publishes decoded HID Digitizer values from captured report fields.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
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

        [[nodiscard]] std::optional<std::uint64_t> contactIdentifier(const Types::Value &value) noexcept
        {
            if(const std::uint64_t *unsignedValue = std::get_if<std::uint64_t>(&value); unsignedValue != nullptr)
            {
                return *unsignedValue;
            }
            if(const std::int64_t *signedValue = std::get_if<std::int64_t>(&value); signedValue != nullptr && *signedValue >= 0)
            {
                return static_cast<std::uint64_t>(*signedValue);
            }
            return std::nullopt;
        }

        [[nodiscard]] std::optional<Types::Value> positionValue(const ContactFieldValue *x, const ContactFieldValue *y) noexcept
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

        [[nodiscard]] ContactFieldValue *findContactValue(ContactState &contact, BackendElementRef element) noexcept
        {
            const auto found = std::find_if(
                contact.values.begin(),
                contact.values.end(),
                [element](const ContactFieldValue &candidate)
                {
                    return candidate.element == element;
                });
            return found == contact.values.end() ? nullptr : &*found;
        }

        [[nodiscard]] ContactFieldValue &storeContactValue(ContactState &contact, BackendElementRef element)
        {
            if(ContactFieldValue *value = findContactValue(contact, element); value != nullptr)
            {
                return *value;
            }
            contact.values.push_back({.element = element});
            return contact.values.back();
        }

        [[nodiscard]] bool sameReportTimestamp(Types::Timestamp left, Types::Timestamp right) noexcept
        {
            return left.receivedAt != Types::Clock::time_point{} && left.receivedAt == right.receivedAt;
        }

    } // namespace

    OperationResult DigitizerDecoder::updateReports(std::span<const RawReportView> reports, DecoderWriter &writer, bool immediate)
    {
        for(const RawReportView &report : reports)
        {
            SourceState *source = findSource(report.source);
            if(source == nullptr || report.fields.empty())
            {
                continue;
            }

            reportObservations_.clear();
            reportObservations_.reserve(report.fields.size());
            for(const Types::HidFieldValue &reported : report.fields)
            {
                FieldState *field = nullptr;
                for(FieldState &candidate : source->fields)
                {
                    if(candidate.identity == reported.identity)
                    {
                        field = &candidate;
                        break;
                    }
                }

                if(field == nullptr)
                {
                    // Usage selectors report the selected usage instead of the descriptor's first usage.
                    for(FieldState &candidate : source->fields)
                    {
                        const Types::HidControlId &identity = candidate.identity;
                        if(identity.usagePage != reported.identity.usagePage || identity.collection != reported.identity.collection ||
                           identity.reportId != reported.identity.reportId || identity.component != reported.identity.component)
                        {
                            continue;
                        }
                        if(field != nullptr)
                        {
                            field = nullptr;
                            break;
                        }
                        field = &candidate;
                    }
                }

                if(field == nullptr)
                {
                    continue;
                }

                const bool invalidated = std::holds_alternative<std::monostate>(reported.value);
                if(invalidated ? !field->known : field->reporting != Types::ReportingMode::Relative && field->known && field->value == reported.value)
                {
                    continue;
                }

                reportObservations_.push_back({
                    .element = field->element,
                    .kind = invalidated ? ObservationKind::Invalidated : ObservationKind::Value,
                    .value = reported.value,
                    .previousValue = field->value,
                    .timestamp = report.timestamp,
                    .cause = Types::EventCause::Reported,
                    .previousKnown = field->known,
                });
                if(std::find(reportElements_.begin(), reportElements_.end(), field->element) == reportElements_.end())
                {
                    reportElements_.push_back(field->element);
                }
            }

            if(auto result = updateObservations(reportObservations_, writer, immediate); !result.ok())
            {
                return result;
            }
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::updateObservations(
        std::span<const ObservationView> observations,
        DecoderWriter &writer,
        bool immediate,
        std::span<const BackendElementRef> reportElements)
    {
        std::vector<ContactReportIdentifier> &identifiers = contactReportIdentifiers_;
        const auto reportedInRawReport = [reportElements](BackendElementRef element)
        {
            return std::find(reportElements.begin(), reportElements.end(), element) != reportElements.end();
        };

        for(std::size_t begin = 0; begin < observations.size();)
        {
            while(begin < observations.size() && reportedInRawReport(observations[begin].element))
            {
                ++begin;
            }
            if(begin == observations.size())
            {
                break;
            }

            const ObservationView &first = observations[begin];
            SourceState *source = findSource(first.element.source);
            if(source == nullptr)
            {
                ++begin;
                continue;
            }

            identifiers.clear();
            const auto reportIdentifierIndex = [&identifiers](ContactKey key)
            {
                const auto found = std::find_if(
                    identifiers.begin(),
                    identifiers.end(),
                    [key](const ContactReportIdentifier &candidate)
                    {
                        return candidate.key == key;
                    });
                return found == identifiers.end() ? identifiers.size() : static_cast<std::size_t>(found - identifiers.begin());
            };

            std::size_t end = begin + 1;
            const FieldState *firstField = findField(*source, first.element);
            const bool contactHasIdentifier =
                firstField != nullptr && isContactField(firstField->kind) &&
                selectField(*source, {firstField->identity.collection, firstField->identity.component}, FieldKind::ContactIdentifier) != nullptr;
            if(firstField != nullptr && firstField->kind == FieldKind::ContactIdentifier)
            {
                identifiers.push_back({.key = {firstField->identity.collection, firstField->identity.component}});
            }

            if(contactHasIdentifier)
            {
                for(; end < observations.size(); ++end)
                {
                    const ObservationView &candidate = observations[end];
                    const bool sameTimestamp = first.timestamp.receivedAt != Types::Clock::time_point{}
                                                   ? sameReportTimestamp(candidate.timestamp, first.timestamp)
                                                   : candidate.timestamp.receivedAt == Types::Clock::time_point{};
                    if(candidate.element.source != first.element.source || !sameTimestamp)
                    {
                        break;
                    }
                    if(reportedInRawReport(candidate.element))
                    {
                        continue;
                    }

                    FieldState *field = findField(*source, candidate.element);
                    if(field == nullptr || field->kind != FieldKind::ContactIdentifier)
                    {
                        continue;
                    }

                    const ContactKey key{field->identity.collection, field->identity.component};
                    if(reportIdentifierIndex(key) != identifiers.size())
                    {
                        break;
                    }
                    identifiers.push_back({.key = key});
                }
            }

            for(std::size_t index = begin; index < end; ++index)
            {
                const ObservationView &observation = observations[index];
                if(reportedInRawReport(observation.element))
                {
                    continue;
                }
                FieldState *field = findField(*source, observation.element);
                if(field == nullptr || field->kind != FieldKind::ContactIdentifier)
                {
                    continue;
                }

                const ContactKey key{field->identity.collection, field->identity.component};
                const std::optional<std::uint64_t> identifier = observation.kind == ObservationKind::Invalidated
                                                                    ? (field->known ? contactIdentifier(field->value) : std::nullopt)
                                                                    : contactIdentifier(observation.value);
                const std::size_t identifierIndex = reportIdentifierIndex(key);
                if(identifierIndex != identifiers.size())
                {
                    identifiers[identifierIndex].identifier = identifier;
                }

                ContactState *contact = findOrCreateContact(*source, key, identifier);
                if(observation.kind == ObservationKind::Invalidated)
                {
                    field->known = false;
                }
                else
                {
                    field->value = observation.value;
                    field->known = true;
                }
                field->timestamp = observation.timestamp;

                ContactFieldValue &contactValue = storeContactValue(*contact, observation.element);
                if(observation.kind == ObservationKind::Invalidated)
                {
                    contactValue.known = false;
                }
                else
                {
                    contactValue.value = observation.value;
                    contactValue.known = true;
                }
                contactValue.timestamp = observation.timestamp;
                contact->valueDirty = true;
            }

            for(std::size_t index = begin; index < end; ++index)
            {
                const ObservationView &observation = observations[index];
                if(reportedInRawReport(observation.element))
                {
                    continue;
                }
                FieldState *field = findField(*source, observation.element);
                if(field == nullptr || field->kind == FieldKind::ContactIdentifier)
                {
                    continue;
                }

                ContactState *contact = nullptr;
                if(isContactField(field->kind))
                {
                    const ContactKey key{field->identity.collection, field->identity.component};
                    const std::size_t identifierIndex = reportIdentifierIndex(key);
                    std::optional<std::uint64_t> identifier{};
                    if(identifierIndex != identifiers.size())
                    {
                        identifier = identifiers[identifierIndex].identifier;
                    }
                    else if(const FieldState *idField = selectField(*source, key, FieldKind::ContactIdentifier); idField != nullptr && idField->known)
                    {
                        identifier = contactIdentifier(idField->value);
                    }
                    contact = findOrCreateContact(*source, key, identifier);
                }

                if(observation.kind == ObservationKind::Invalidated)
                {
                    field->known = false;
                }
                else
                {
                    field->value = observation.value;
                    field->known = true;
                }
                field->timestamp = observation.timestamp;

                if(contact != nullptr)
                {
                    ContactFieldValue &contactValue = storeContactValue(*contact, observation.element);
                    if(observation.kind == ObservationKind::Invalidated)
                    {
                        contactValue.known = false;
                    }
                    else
                    {
                        contactValue.value = observation.value;
                        contactValue.known = true;
                    }
                    contactValue.timestamp = observation.timestamp;
                    contact->valueDirty = true;
                }

                if(SourceOutputState *output = findSourceOutput(*source, observation.element); output != nullptr)
                {
                    output->valueDirty = true;
                }

                if(!immediate && field->reporting == Types::ReportingMode::Relative && observation.kind != ObservationKind::Invalidated)
                {
                    if(sourceOutputApplies(*source, *field))
                    {
                        if(const std::optional<SourceOutputKind> kind = sourceOutputKind(field->kind); kind.has_value())
                        {
                            const auto reported =
                                writer.report(source->source, sourceOutputKey(field->identity), observation.value, observation.timestamp);
                            if(!reported.ok())
                            {
                                return OperationResult::failure(reported.status());
                            }
                        }
                    }
                    else if(contact != nullptr)
                    {
                        for(std::size_t outputIndex = 0; outputIndex < contact->outputs.size(); ++outputIndex)
                        {
                            const OutputKind output = static_cast<OutputKind>(outputIndex);
                            if(output == OutputKind::Active || output == OutputKind::Position || fieldForOutput(*source, *contact, output) != field)
                            {
                                continue;
                            }

                            if(!contact->outputs[outputIndex].registered)
                            {
                                if(auto result = synchronizeContact(*source, *contact, writer, false); !result.ok())
                                {
                                    return result;
                                }
                            }
                            const auto reported = writer.report(
                                source->source,
                                contactKey(contact->key, contact->displayIndex, output),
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

            begin = end;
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
                const ContactFieldValue *xValue = x == nullptr ? nullptr : findContactValue(contact, x->element);
                const ContactFieldValue *yValue = y == nullptr ? nullptr : findContactValue(contact, y->element);
                current = positionValue(xValue, yValue);
                if(x != nullptr && y != nullptr && xValue != nullptr && yValue != nullptr)
                {
                    timestamp = xValue->timestamp.receivedAt < yValue->timestamp.receivedAt ? yValue->timestamp : xValue->timestamp;
                }
            }
            else if(field != nullptr)
            {
                const ContactFieldValue *value = findContactValue(contact, field->element);
                if(value != nullptr && value->known)
                {
                    current = value->value;
                    timestamp = value->timestamp;
                }
            }

            if(!current.has_value())
            {
                if(output.known && !immediate)
                {
                    const auto invalidated = writer.invalidate(source.source, contactKey(contact.key, contact.displayIndex, kind), timestamp);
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

            const auto reported = writer.report(source.source, contactKey(contact.key, contact.displayIndex, kind), *current, timestamp);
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
