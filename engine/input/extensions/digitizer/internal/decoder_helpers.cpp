/// @file decoder_helpers.cpp
/// @brief Resolves HID Digitizer fields and source state.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include <algorithm>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    bool isSourceOutputField(FieldKind kind) noexcept
    {
        return !isContactField(kind) && kind != FieldKind::Count;
    }

    bool hasContactMarker(const SourceState &source, ContactKey key) noexcept
    {
        return std::any_of(
            source.fields.begin(),
            source.fields.end(),
            [key](const FieldState &field)
            {
                return field.identity.collection == key.collection && field.identity.component == key.component && isContactField(field.kind) &&
                       isDigitizerMarker(field.kind);
            });
    }

    FieldState *selectField(SourceState &source, ContactKey key, FieldKind kind) noexcept
    {
        FieldState *selected = nullptr;
        for(FieldState &field : source.fields)
        {
            if(field.identity.collection != key.collection || field.identity.component != key.component || field.kind != kind)
            {
                continue;
            }
            if(selected == nullptr || field.identity.reportId < selected->identity.reportId ||
               (field.identity.reportId == selected->identity.reportId && field.element.slot < selected->element.slot))
            {
                selected = &field;
            }
        }
        return selected;
    }

    const FieldState *selectField(const SourceState &source, ContactKey key, FieldKind kind) noexcept
    {
        const FieldState *selected = nullptr;
        for(const FieldState &field : source.fields)
        {
            if(field.identity.collection != key.collection || field.identity.component != key.component || field.kind != kind)
            {
                continue;
            }
            if(selected == nullptr || field.identity.reportId < selected->identity.reportId ||
               (field.identity.reportId == selected->identity.reportId && field.element.slot < selected->element.slot))
            {
                selected = &field;
            }
        }
        return selected;
    }

    FieldState *findField(SourceState &source, BackendElementRef element) noexcept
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

    SourceOutputState *findSourceOutput(SourceState &source, BackendElementRef element) noexcept
    {
        const auto found = std::find_if(
            source.outputs.begin(),
            source.outputs.end(),
            [element](const SourceOutputState &candidate)
            {
                return candidate.element == element;
            });
        return found == source.outputs.end() ? nullptr : &*found;
    }

    const SourceOutputState *findSourceOutput(const SourceState &source, BackendElementRef element) noexcept
    {
        const auto found = std::find_if(
            source.outputs.begin(),
            source.outputs.end(),
            [element](const SourceOutputState &candidate)
            {
                return candidate.element == element;
            });
        return found == source.outputs.end() ? nullptr : &*found;
    }

    std::optional<SourceOutputKind> sourceOutputKind(FieldKind kind) noexcept
    {
        switch(kind)
        {
        case FieldKind::ContactCount:
            return SourceOutputKind::ContactCount;
        case FieldKind::ContactCountMaximum:
            return SourceOutputKind::ContactCountMaximum;
        case FieldKind::ScanTime:
            return std::nullopt;
        case FieldKind::DeviceMode:
            return SourceOutputKind::DeviceMode;
        case FieldKind::DeviceIdentifier:
            return SourceOutputKind::DeviceIdentifier;
        case FieldKind::PadType:
            return SourceOutputKind::PadType;
        case FieldKind::LatencyMode:
            return SourceOutputKind::LatencyMode;
        case FieldKind::MechanicalForce:
            return SourceOutputKind::MechanicalForce;
        case FieldKind::SurfaceSwitch:
            return SourceOutputKind::SurfaceSwitch;
        case FieldKind::ButtonSwitch:
            return SourceOutputKind::ButtonSwitch;
        case FieldKind::DigitizerButton:
            return SourceOutputKind::DigitizerButton;
        case FieldKind::GenericDigitizerValue:
            return SourceOutputKind::DigitizerUsage;
        case FieldKind::TipSwitch:
        case FieldKind::SecondaryTipSwitch:
        case FieldKind::BarrelSwitch:
        case FieldKind::Eraser:
        case FieldKind::TabletPick:
        case FieldKind::InRange:
        case FieldKind::Touch:
        case FieldKind::Untouch:
        case FieldKind::Tap:
        case FieldKind::TouchValid:
        case FieldKind::DataValid:
        case FieldKind::Invert:
        case FieldKind::ContactIdentifier:
        case FieldKind::X:
        case FieldKind::Y:
        case FieldKind::Pressure:
        case FieldKind::BarrelPressure:
        case FieldKind::SecondaryBarrelSwitch:
        case FieldKind::Quality:
        case FieldKind::TransducerIndex:
        case FieldKind::BatteryStrength:
        case FieldKind::XTilt:
        case FieldKind::YTilt:
        case FieldKind::Azimuth:
        case FieldKind::Altitude:
        case FieldKind::Twist:
        case FieldKind::Width:
        case FieldKind::Height:
        case FieldKind::Count:
            return std::nullopt;
        }
        return std::nullopt;
    }

    const FieldState *fieldForOutput(const SourceState &source, const ContactState &contact, OutputKind output) noexcept
    {
        switch(output)
        {
        case OutputKind::Active:
        {
            const FieldState *tipSwitch = selectField(source, contact.key, FieldKind::TipSwitch);
            if(tipSwitch != nullptr && tipSwitch->valueKind == Types::ValueKind::Boolean && tipSwitch->reporting == Types::ReportingMode::Absolute)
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
        case OutputKind::Quality:
            return selectField(source, contact.key, FieldKind::Quality);
        case OutputKind::TouchValid:
            return selectField(source, contact.key, FieldKind::TouchValid);
        case OutputKind::ContactIdentifier:
            return selectField(source, contact.key, FieldKind::ContactIdentifier);
        case OutputKind::Position:
            return nullptr;
        case OutputKind::Pressure:
            return selectField(source, contact.key, FieldKind::Pressure);
        case OutputKind::BarrelPressure:
            return selectField(source, contact.key, FieldKind::BarrelPressure);
        case OutputKind::SecondaryBarrelSwitch:
            return selectField(source, contact.key, FieldKind::SecondaryBarrelSwitch);
        case OutputKind::Touch:
            return selectField(source, contact.key, FieldKind::Touch);
        case OutputKind::Untouch:
            return selectField(source, contact.key, FieldKind::Untouch);
        case OutputKind::Tap:
            return selectField(source, contact.key, FieldKind::Tap);
        case OutputKind::DataValid:
            return selectField(source, contact.key, FieldKind::DataValid);
        case OutputKind::TransducerIndex:
            return selectField(source, contact.key, FieldKind::TransducerIndex);
        case OutputKind::BatteryStrength:
            return selectField(source, contact.key, FieldKind::BatteryStrength);
        case OutputKind::Invert:
            return selectField(source, contact.key, FieldKind::Invert);
        case OutputKind::SecondaryTipSwitch:
            return selectField(source, contact.key, FieldKind::SecondaryTipSwitch);
        case OutputKind::BarrelSwitch:
            return selectField(source, contact.key, FieldKind::BarrelSwitch);
        case OutputKind::Eraser:
            return selectField(source, contact.key, FieldKind::Eraser);
        case OutputKind::TabletPick:
            return selectField(source, contact.key, FieldKind::TabletPick);
        case OutputKind::XTilt:
            return selectField(source, contact.key, FieldKind::XTilt);
        case OutputKind::YTilt:
            return selectField(source, contact.key, FieldKind::YTilt);
        case OutputKind::Azimuth:
            return selectField(source, contact.key, FieldKind::Azimuth);
        case OutputKind::Altitude:
            return selectField(source, contact.key, FieldKind::Altitude);
        case OutputKind::Twist:
            return selectField(source, contact.key, FieldKind::Twist);
        case OutputKind::Width:
            return selectField(source, contact.key, FieldKind::Width);
        case OutputKind::Height:
            return selectField(source, contact.key, FieldKind::Height);
        case OutputKind::Count:
            break;
        }
        return nullptr;
    }

    bool hasDigitizerCollection(const SourceState &source, Types::HidControlId identity) noexcept
    {
        return std::any_of(
            source.fields.begin(),
            source.fields.end(),
            [identity](const FieldState &field)
            {
                return field.identity.collection == identity.collection && isDigitizerMarker(field.kind);
            });
    }

    bool sourceOutputApplies(const SourceState &source, const FieldState &field) noexcept
    {
        if(field.kind == FieldKind::ScanTime)
        {
            // Recognize and hide report timing metadata without publishing it as a control.
            return true;
        }
        if(field.kind == FieldKind::DigitizerButton || field.kind == FieldKind::MechanicalForce)
        {
            return hasDigitizerCollection(source, field.identity);
        }
        return sourceOutputKind(field.kind).has_value();
    }

} // namespace GameWIP::Input::Extensions::Digitizer::Internal
