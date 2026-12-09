/// @file decoder_descriptors.cpp
/// @brief Tracks HID Digitizer fields and publishes contact descriptors.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    namespace
    {
        [[nodiscard]] bool hasDigitizerMarker(const SourceState &source, ContactKey key) noexcept
        {
            return std::any_of(
                source.fields.begin(),
                source.fields.end(),
                [key](const FieldState &field)
                {
                    return field.identity.collection == key.collection && field.identity.component == key.component &&
                           isDigitizerMarker(field.kind);
                });
        }

        [[nodiscard]] bool hasField(const SourceState &source, ContactKey key) noexcept
        {
            return std::any_of(
                source.fields.begin(),
                source.fields.end(),
                [key](const FieldState &field)
                {
                    return field.identity.collection == key.collection && field.identity.component == key.component;
                });
        }

        [[nodiscard]] bool hasContactMarker(const SourceState &source) noexcept
        {
            return std::any_of(
                source.fields.begin(),
                source.fields.end(),
                [](const FieldState &field)
                {
                    return isDigitizerMarker(field.kind);
                });
        }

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

        [[nodiscard]] bool isAbsoluteBoolean(const FieldState *field) noexcept
        {
            return field != nullptr && field->valueKind == Types::ValueKind::Boolean && field->reporting == Types::ReportingMode::Absolute;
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

    FieldState *DigitizerDecoder::findField(SourceState &source, BackendElementRef element) noexcept
    {
        const auto found = std::find_if(
            source.fields.begin(),
            source.fields.end(),
            [element](const FieldState &candidate)
            {
                return candidate.element == element;
            });
        return found == source.fields.end() ? nullptr : &*found;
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
            }

            // Source state can change on an immediate hotplug callback. Keep it queued for a capture callback if values need invalidating.
            if(immediate && !source->connected)
            {
                for(ContactState &contact : source->contacts)
                {
                    contact.valueDirty = true;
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

            if(*kind == FieldKind::ScanTime)
            {
                for(ContactState &candidate : source->contacts)
                {
                    candidate.descriptorDirty = true;
                }
                continue;
            }

            const ContactKey key{identity.collection, identity.component};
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

            if(auto result = synchronizeSourceMetadata(source, writer); !result.ok())
            {
                return result;
            }

            source.contacts.erase(
                std::remove_if(
                    source.contacts.begin(),
                    source.contacts.end(),
                    [&source](const ContactState &contact)
                    {
                        return !hasField(source, contact.key);
                    }),
                source.contacts.end());
        }
        return OperationResult::success();
    }

    OperationResult DigitizerDecoder::synchronizeContact(SourceState &source, ContactState &contact, DecoderWriter &writer, bool)
    {
        const bool hasDigitizer = hasDigitizerMarker(source, contact.key);
        const FieldState *tipSwitch = selectField(source, contact.key, FieldKind::TipSwitch);
        const FieldState *inRange = selectField(source, contact.key, FieldKind::InRange);
        const FieldState *confidence = selectField(source, contact.key, FieldKind::Confidence);
        const FieldState *identifier = selectField(source, contact.key, FieldKind::ContactIdentifier);
        const FieldState *x = selectField(source, contact.key, FieldKind::X);
        const FieldState *y = selectField(source, contact.key, FieldKind::Y);
        const FieldState *pressure = selectField(source, contact.key, FieldKind::Pressure);
        const FieldState *width = selectField(source, contact.key, FieldKind::Width);
        const FieldState *height = selectField(source, contact.key, FieldKind::Height);
        const FieldState *active = isAbsoluteBoolean(tipSwitch) ? tipSwitch : (isAbsoluteBoolean(inRange) ? inRange : nullptr);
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

        const auto setMirroredOutput = [&](OutputKind output, const FieldState *field) -> OperationResult
        {
            if(field == nullptr)
            {
                return setOutput(output, nullptr, Types::ValueKind::None, Types::ReportingMode::Absolute, {}, {});
            }
            return setOutput(output, field, field->valueKind, field->reporting, Types::ControlIdentity{.hid = field->identity}, field->components);
        };

        if(auto result = setOutput(
               OutputKind::Active,
               active,
               active == nullptr ? Types::ValueKind::None : Types::ValueKind::Boolean,
               Types::ReportingMode::Absolute,
               active == nullptr ? Types::ControlIdentity{} : Types::ControlIdentity{.hid = active->identity},
               {});
           !result.ok())
        {
            return result;
        }
        if(auto result = setMirroredOutput(OutputKind::InRange, inRange); !result.ok())
        {
            return result;
        }
        if(auto result = setMirroredOutput(OutputKind::Confidence, confidence); !result.ok())
        {
            return result;
        }
        if(auto result = setMirroredOutput(OutputKind::ContactIdentifier, identifier); !result.ok())
        {
            return result;
        }
        if(auto result = setOutput(
               OutputKind::Position,
               positionKind == Types::ValueKind::None ? nullptr : x,
               positionKind,
               Types::ReportingMode::Absolute,
               {},
               positionKind == Types::ValueKind::None ? std::span<const Types::ComponentInfo>{}
                                                      : std::span<const Types::ComponentInfo>{positionComponents});
           !result.ok())
        {
            return result;
        }
        if(auto result = setMirroredOutput(OutputKind::Pressure, pressure); !result.ok())
        {
            return result;
        }
        if(auto result = setMirroredOutput(OutputKind::Width, width); !result.ok())
        {
            return result;
        }
        if(auto result = setMirroredOutput(OutputKind::Height, height); !result.ok())
        {
            return result;
        }

        const auto updateNativeVisibility = [&](FieldState &field) -> OperationResult
        {
            if(field.kind == FieldKind::ScanTime || field.identity.collection != contact.key.collection ||
               field.identity.component != contact.key.component)
            {
                return OperationResult::success();
            }

            bool owned = false;
            if(hasDigitizer)
            {
                switch(field.kind)
                {
                case FieldKind::TipSwitch:
                    owned = active == &field;
                    break;
                case FieldKind::InRange:
                case FieldKind::Confidence:
                case FieldKind::ContactIdentifier:
                case FieldKind::Pressure:
                case FieldKind::Width:
                case FieldKind::Height:
                    owned = hasValue(&field);
                    break;
                case FieldKind::X:
                    owned = positionKind != Types::ValueKind::None && x == &field;
                    break;
                case FieldKind::Y:
                    owned = positionKind != Types::ValueKind::None && y == &field;
                    break;
                case FieldKind::ScanTime:
                case FieldKind::Count:
                    break;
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

    OperationResult DigitizerDecoder::synchronizeSourceMetadata(SourceState &source, DecoderWriter &writer)
    {
        const bool ownsScanTime = hasContactMarker(source);
        for(FieldState &field : source.fields)
        {
            if(field.kind == FieldKind::ScanTime)
            {
                if(auto result = setSuppressed(field, ownsScanTime, writer, false); !result.ok())
                {
                    return result;
                }
            }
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
        return OperationResult::success();
    }
} // namespace GameWIP::Input::Extensions::Digitizer::Internal
