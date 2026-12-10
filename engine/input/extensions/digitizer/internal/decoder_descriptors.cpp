/// @file decoder_descriptors.cpp
/// @brief Tracks HID Digitizer fields and publishes decoded descriptors.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    namespace
    {
        [[nodiscard]] bool hasValue(const FieldState *field) noexcept
        {
            return field != nullptr && field->valueKind != Types::ValueKind::None;
        }

        [[nodiscard]] OperationResult setSuppressed(FieldState &field, bool wanted, DecoderWriter &writer, bool observeValues = false)
        {
            if(field.suppressed == wanted)
            {
                return OperationResult::success();
            }

            const auto result = wanted ? writer.suppressElement(field.element, observeValues) : writer.restoreElement(field.element);
            if(!result.ok())
            {
                return OperationResult::failure(result.status());
            }
            field.suppressed = wanted;
            return OperationResult::success();
        }

        [[nodiscard]] bool isScalarNumeric(Types::ValueKind kind) noexcept
        {
            return kind == Types::ValueKind::SignedInteger || kind == Types::ValueKind::UnsignedInteger || kind == Types::ValueKind::Float32 ||
                   kind == Types::ValueKind::Float64;
        }

        [[nodiscard]] Types::ValueKind positionValueKind(Types::ValueKind x, Types::ValueKind y) noexcept
        {
            if(!isScalarNumeric(x) || !isScalarNumeric(y))
            {
                return Types::ValueKind::None;
            }
            if(x == Types::ValueKind::SignedInteger && y == Types::ValueKind::SignedInteger)
            {
                return Types::ValueKind::Vector2I64;
            }
            if(x == Types::ValueKind::UnsignedInteger && y == Types::ValueKind::UnsignedInteger)
            {
                return Types::ValueKind::Vector2U64;
            }
            return Types::ValueKind::Vector2F64;
        }

        [[nodiscard]] Types::NumericStorage storageFor(Types::ValueKind kind) noexcept
        {
            switch(kind)
            {
            case Types::ValueKind::SignedInteger:
            case Types::ValueKind::Vector2I64:
                return Types::NumericStorage::Signed64;
            case Types::ValueKind::UnsignedInteger:
            case Types::ValueKind::Vector2U64:
                return Types::NumericStorage::Unsigned64;
            case Types::ValueKind::Float32:
                return Types::NumericStorage::Float32;
            case Types::ValueKind::Float64:
            case Types::ValueKind::Vector2F64:
                return Types::NumericStorage::Float64;
            case Types::ValueKind::None:
            case Types::ValueKind::Boolean:
            case Types::ValueKind::Vector2F32:
            case Types::ValueKind::Vector3I64:
            case Types::ValueKind::Vector3U64:
            case Types::ValueKind::Vector3F32:
            case Types::ValueKind::Vector3F64:
            case Types::ValueKind::QuaternionF32:
            case Types::ValueKind::QuaternionF64:
            case Types::ValueKind::Spatial:
                return Types::NumericStorage::Unknown;
            }
        }

        [[nodiscard]] Types::ComponentInfo positionComponent(
            const FieldState &field,
            std::uint8_t index,
            std::string_view name,
            Types::ValueKind kind)
        {
            Types::ComponentInfo component{};
            if(!field.components.empty())
            {
                component = field.components.front();
            }
            component.index = index;
            component.name.assign(name);
            component.numeric.nativeStorage = storageFor(kind);
            return component;
        }

        [[nodiscard]] bool hasDiscreteValue(FieldKind kind) noexcept
        {
            return kind == FieldKind::ContactIdentifier || kind == FieldKind::TransducerIndex;
        }

        [[nodiscard]] std::optional<Types::Unit> sourceOutputUnit(SourceOutputKind kind) noexcept
        {
            if(kind == SourceOutputKind::ContactCount || kind == SourceOutputKind::ContactCountMaximum)
            {
                return Types::Unit::Count;
            }
            return std::nullopt;
        }
    } // namespace

    SourceState *DigitizerDecoder::findSource(BackendSourceRef source) noexcept
    {
        const auto found = std::find_if(
            sources_.begin(),
            sources_.end(),
            [source](const SourceState &candidate)
            {
                return candidate.source == source;
            });
        return found == sources_.end() ? nullptr : &*found;
    }

    ContactState *DigitizerDecoder::findContact(SourceState &source, ContactKey key) noexcept
    {
        const auto found = std::find_if(
            source.contacts.begin(),
            source.contacts.end(),
            [key](const ContactState &candidate)
            {
                return candidate.key == key;
            });
        return found == source.contacts.end() ? nullptr : &*found;
    }

    OperationResult DigitizerDecoder::updateSources(std::span<const SourceChangeView> changes, DecoderWriter &writer, bool immediate)
    {
        for(const SourceChangeView &change : changes)
        {
            auto source = std::find_if(
                sources_.begin(),
                sources_.end(),
                [&change](const SourceState &candidate)
                {
                    return candidate.source == change.source;
                });

            if(change.change == DescriptorChange::Removed)
            {
                if(source == sources_.end())
                {
                    continue;
                }
                if(auto result = removeSourceControls(*source, writer); !result.ok())
                {
                    return result;
                }
                sources_.erase(source);
                continue;
            }

            if(source == sources_.end())
            {
                sources_.push_back({.source = change.source});
                source = std::prev(sources_.end());
            }

            const bool wasConnected = source->connected;
            source->connected = change.descriptor.connected;
            if(wasConnected != source->connected)
            {
                for(FieldState &field : source->fields)
                {
                    field.known = false;
                }
                for(ContactState &contact : source->contacts)
                {
                    contact.valueDirty = true;
                }
                for(SourceOutputState &output : source->outputs)
                {
                    output.valueDirty = true;
                }
            }

            // Source state can change on an immediate hotplug callback. Keep it queued for a capture callback if values need invalidating.
            if(immediate && !source->connected)
            {
                for(ContactState &contact : source->contacts)
                {
                    contact.valueDirty = true;
                }
                for(SourceOutputState &output : source->outputs)
                {
                    output.valueDirty = true;
                }
            }
            for(ContactState &contact : source->contacts)
            {
                contact.descriptorDirty = true;
            }
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::updateElements(std::span<const ElementChangeView> changes, DecoderWriter &writer, bool)
    {
        for(const ElementChangeView &change : changes)
        {
            SourceState *source = findSource(change.element.source);
            if(source == nullptr)
            {
                continue;
            }

            FieldState *previousField = findField(*source, change.element);
            if(previousField != nullptr)
            {
                if(SourceOutputState *output = findSourceOutput(*source, change.element); output != nullptr)
                {
                    output->descriptorDirty = true;
                    output->valueDirty = true;
                }
                if(previousField->suppressed)
                {
                    if(auto result = setSuppressed(*previousField, false, writer); !result.ok())
                    {
                        return result;
                    }
                }
                const ContactKey previousKey{previousField->identity.collection, previousField->identity.component};
                if(ContactState *contact = findContact(*source, previousKey); contact != nullptr)
                {
                    contact->descriptorDirty = true;
                    contact->valueDirty = true;
                }
                source->fields.erase(source->fields.begin() + std::distance(source->fields.data(), previousField));
            }

            if(change.change == DescriptorChange::Removed || !change.descriptor.identity.hid.has_value())
            {
                for(ContactState &contact : source->contacts)
                {
                    contact.descriptorDirty = true;
                }
                continue;
            }

            const Types::HidControlId identity = *change.descriptor.identity.hid;
            const std::optional<FieldKind> kind = fieldKind(identity);
            if(!kind.has_value())
            {
                for(ContactState &contact : source->contacts)
                {
                    contact.descriptorDirty = true;
                }
                continue;
            }

            FieldState field{
                .element = change.element,
                .identity = identity,
                .kind = *kind,
                .valueKind = change.descriptor.kind,
                .reporting = change.descriptor.reporting,
                .components = std::vector<Types::ComponentInfo>{change.descriptor.components.begin(), change.descriptor.components.end()},
            };
            source->fields.push_back(std::move(field));

            for(SourceOutputState &output : source->outputs)
            {
                output.descriptorDirty = true;
            }

            if(isSourceOutputField(*kind))
            {
                for(ContactState &candidate : source->contacts)
                {
                    candidate.descriptorDirty = true;
                }
                continue;
            }

            const ContactKey key{identity.collection, identity.component};
            if(!isContactField(*kind) || !hasContactMarker(*source, key))
            {
                for(ContactState &candidate : source->contacts)
                {
                    candidate.descriptorDirty = true;
                }
                continue;
            }

            ContactState *contact = findContact(*source, key);
            if(contact == nullptr)
            {
                source->contacts.push_back({.key = key, .displayIndex = source->nextContactIndex++});
                contact = &source->contacts.back();
            }

            contact->descriptorDirty = true;
            contact->valueDirty = true;

            // A newly added Digitizer marker may make the source eligible and expose positions already in the descriptor.
            for(ContactState &candidate : source->contacts)
            {
                candidate.descriptorDirty = true;
                candidate.valueDirty = true;
            }
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::synchronizeContacts(DecoderWriter &writer, bool immediate)
    {
        for(SourceState &source : sources_)
        {
            for(ContactState &contact : source.contacts)
            {
                if(contact.descriptorDirty)
                {
                    if(auto result = synchronizeContact(source, contact, writer, immediate); !result.ok())
                    {
                        return result;
                    }
                }
                if(contact.valueDirty && !immediate)
                {
                    if(auto result = publishContactValues(source, contact, writer, false); !result.ok())
                    {
                        return result;
                    }
                }
            }

            if(auto result = synchronizeSourceMetadata(source, writer, immediate); !result.ok())
            {
                return result;
            }

            source.contacts.erase(
                std::remove_if(
                    source.contacts.begin(),
                    source.contacts.end(),
                    [&source](const ContactState &contact)
                    {
                        return !hasContactMarker(source, contact.key);
                    }),
                source.contacts.end());
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::synchronizeContact(SourceState &source, ContactState &contact, DecoderWriter &writer, bool)
    {
        const bool hasDigitizer = hasContactMarker(source, contact.key);
        const FieldState *x = selectField(source, contact.key, FieldKind::X);
        const FieldState *y = selectField(source, contact.key, FieldKind::Y);
        const FieldState *active = fieldForOutput(source, contact, OutputKind::Active);
        const Types::ValueKind positionKind =
            (x != nullptr && y != nullptr && x->reporting == Types::ReportingMode::Absolute && y->reporting == Types::ReportingMode::Absolute)
                ? positionValueKind(x->valueKind, y->valueKind)
                : Types::ValueKind::None;
        const std::array positionComponents{
            x == nullptr ? Types::ComponentInfo{} : positionComponent(*x, 0, "X", positionKind),
            y == nullptr ? Types::ComponentInfo{} : positionComponent(*y, 1, "Y", positionKind),
        };

        const auto setOutput = [&](OutputKind output,
                                   const FieldState *field,
                                   Types::ValueKind kind,
                                   Types::ReportingMode reporting,
                                   Types::ControlIdentity identity,
                                   std::span<const Types::ComponentInfo> components) -> OperationResult
        {
            OutputState &outputState = contact.outputs[static_cast<std::size_t>(output)];
            const bool wanted = hasDigitizer && field != nullptr && kind != Types::ValueKind::None;
            const std::string key = contactKey(contact.key, output);

            if(!wanted)
            {
                if(outputState.registered)
                {
                    const auto removed = writer.removeElement(source.source, key);
                    if(!removed.ok())
                    {
                        return OperationResult::failure(removed.status());
                    }
                    outputState = {};
                }
                return OperationResult::success();
            }

            if(outputState.registered && outputState.kind != kind)
            {
                const auto removed = writer.removeElement(source.source, key);
                if(!removed.ok())
                {
                    return OperationResult::failure(removed.status());
                }
                outputState = {};
            }

            const std::string name = contactName(contact.displayIndex, output);
            const DecodedElementDescriptor descriptor{
                .name = name,
                .persistentKey = key,
                .identity = identity,
                .kind = kind,
                .reporting = reporting,
                .components = components,
            };
            const auto added = writer.addElement(source.source, key, descriptor);
            if(!added.ok())
            {
                return OperationResult::failure(added.status());
            }
            outputState.kind = kind;
            outputState.reporting = reporting;
            outputState.registered = true;
            return OperationResult::success();
        };

        for(std::size_t index = 0; index < contact.outputs.size(); ++index)
        {
            const OutputKind output = static_cast<OutputKind>(index);
            const FieldState *field = fieldForOutput(source, contact, output);
            Types::ValueKind kind = field == nullptr ? Types::ValueKind::None : field->valueKind;
            Types::ReportingMode reporting = field == nullptr ? Types::ReportingMode::Absolute : field->reporting;
            Types::ControlIdentity identity = field == nullptr ? Types::ControlIdentity{} : Types::ControlIdentity{.hid = field->identity};
            std::vector<Types::ComponentInfo> components{};

            if(output == OutputKind::Position)
            {
                field = positionKind == Types::ValueKind::None ? nullptr : x;
                kind = positionKind;
                reporting = Types::ReportingMode::Absolute;
                identity = field == nullptr ? Types::ControlIdentity{} : Types::ControlIdentity{.hid = field->identity};
                if(field != nullptr)
                {
                    components.assign(positionComponents.begin(), positionComponents.end());
                }
            }
            else if(output == OutputKind::Active)
            {
                kind = active == nullptr ? Types::ValueKind::None : Types::ValueKind::Boolean;
                reporting = Types::ReportingMode::Absolute;
                identity = active == nullptr ? Types::ControlIdentity{} : Types::ControlIdentity{.hid = active->identity};
            }
            else if(field != nullptr)
            {
                components = outputComponents(*field, hasDiscreteValue(field->kind));
            }

            if(auto result = setOutput(output, field, kind, reporting, identity, components); !result.ok())
            {
                return result;
            }
        }

        const auto updateNativeVisibility = [&](FieldState &field) -> OperationResult
        {
            if(!isContactField(field.kind) || field.identity.collection != contact.key.collection ||
               field.identity.component != contact.key.component)
            {
                return OperationResult::success();
            }

            bool owned = false;
            if(hasDigitizer)
            {
                if(field.kind == FieldKind::X)
                {
                    owned = positionKind != Types::ValueKind::None && x == &field;
                }
                else if(field.kind == FieldKind::Y)
                {
                    owned = positionKind != Types::ValueKind::None && y == &field;
                }
                else if(field.kind == FieldKind::TipSwitch)
                {
                    owned = active == &field;
                }
                else
                {
                    for(std::size_t index = 0; index < contact.outputs.size(); ++index)
                    {
                        const OutputKind output = static_cast<OutputKind>(index);
                        if(output != OutputKind::Active && output != OutputKind::Position && contact.outputs[index].registered &&
                           fieldForOutput(source, contact, output) == &field)
                        {
                            owned = hasValue(&field);
                            break;
                        }
                    }
                }
            }

            return setSuppressed(field, owned, writer, owned);
        };

        for(FieldState &field : source.fields)
        {
            if(auto result = updateNativeVisibility(field); !result.ok())
            {
                return result;
            }
        }

        contact.descriptorDirty = false;
        contact.valueDirty = true;
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::synchronizeSourceMetadata(SourceState &source, DecoderWriter &writer, bool immediate)
    {
        for(FieldState &field : source.fields)
        {
            if(!isSourceOutputField(field.kind))
            {
                continue;
            }

            const bool wanted = field.valueKind != Types::ValueKind::None && sourceOutputApplies(source, field);
            if(auto result = setSuppressed(field, wanted, writer, wanted); !result.ok())
            {
                return result;
            }
            if(!wanted)
            {
                continue;
            }

            const std::optional<SourceOutputKind> kind = sourceOutputKind(field.kind);
            if(!kind.has_value())
            {
                continue;
            }

            SourceOutputState *output = findSourceOutput(source, field.element);
            if(output == nullptr)
            {
                source.outputs.push_back({.element = field.element, .identity = field.identity, .kind = *kind});
                output = &source.outputs.back();
            }
            else if(output->identity != field.identity)
            {
                if(output->output.registered)
                {
                    const auto removed = writer.removeElement(source.source, sourceOutputKey(output->identity));
                    if(!removed.ok())
                    {
                        return OperationResult::failure(removed.status());
                    }
                }
                output->output = {};
                output->kind = *kind;
                output->identity = field.identity;
                output->descriptorDirty = true;
                output->valueDirty = true;
            }
            else if(output->kind != *kind)
            {
                output->kind = *kind;
                output->descriptorDirty = true;
                output->valueDirty = true;
            }
        }

        for(auto output = source.outputs.begin(); output != source.outputs.end();)
        {
            const FieldState *field = findField(source, output->element);
            const std::optional<SourceOutputKind> kind = field == nullptr ? std::nullopt : sourceOutputKind(field->kind);
            const bool wanted = field != nullptr && field->valueKind != Types::ValueKind::None && sourceOutputApplies(source, *field) &&
                                kind.has_value() && *kind == output->kind;
            if(wanted)
            {
                ++output;
                continue;
            }

            if(output->output.registered)
            {
                const auto removed = writer.removeElement(source.source, sourceOutputKey(output->identity));
                if(!removed.ok())
                {
                    return OperationResult::failure(removed.status());
                }
            }
            output = source.outputs.erase(output);
        }

        for(SourceOutputState &output : source.outputs)
        {
            const FieldState *field = findField(source, output.element);
            if(field == nullptr)
            {
                continue;
            }

            const std::string key = sourceOutputKey(field->identity);
            if(output.descriptorDirty || !output.output.registered)
            {
                std::vector<Types::ComponentInfo> components =
                    outputComponents(*field, hasDiscreteSourceValue(output.kind, field->identity), sourceOutputUnit(output.kind));
                if(output.kind == SourceOutputKind::ScanTime)
                {
                    for(Types::ComponentInfo &component : components)
                    {
                        if(component.numeric.unit == Types::Unit::Unspecified)
                        {
                            component.numeric.unit = Types::Unit::Second;
                            component.numeric.unitExponent = -4;
                        }
                    }
                }
                const std::string name = sourceOutputLabel(output.kind, field->identity);
                const DecodedElementDescriptor descriptor{
                    .name = name,
                    .persistentKey = key,
                    .identity = Types::ControlIdentity{.hid = field->identity},
                    .kind = field->valueKind,
                    .reporting = field->reporting,
                    .components = components,
                };
                const auto added = writer.addElement(source.source, key, descriptor);
                if(!added.ok())
                {
                    return OperationResult::failure(added.status());
                }
                output.output.kind = field->valueKind;
                output.output.reporting = field->reporting;
                output.output.registered = true;
                output.descriptorDirty = false;
            }
        }

        if(auto result = publishSourceValues(source, writer, immediate); !result.ok())
        {
            return result;
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::removeSourceControls(SourceState &source, DecoderWriter &writer)
    {
        for(FieldState &field : source.fields)
        {
            if(auto result = setSuppressed(field, false, writer); !result.ok())
            {
                return result;
            }
        }

        for(ContactState &contact : source.contacts)
        {
            for(std::size_t index = 0; index < contact.outputs.size(); ++index)
            {
                if(!contact.outputs[index].registered)
                {
                    continue;
                }
                const auto removed = writer.removeElement(source.source, contactKey(contact.key, static_cast<OutputKind>(index)));
                if(!removed.ok())
                {
                    return OperationResult::failure(removed.status());
                }
            }
        }

        for(const SourceOutputState &output : source.outputs)
        {
            if(!output.output.registered)
            {
                continue;
            }
            const auto removed = writer.removeElement(source.source, sourceOutputKey(output.identity));
            if(!removed.ok())
            {
                return OperationResult::failure(removed.status());
            }
        }
        return OperationResult::success();
    }
} // namespace GameWIP::Input::Extensions::Digitizer::Internal
