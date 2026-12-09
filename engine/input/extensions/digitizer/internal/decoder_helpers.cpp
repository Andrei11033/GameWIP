/// @file decoder_helpers.cpp
/// @brief Shared HID Digitizer usage and contact helpers.
#include "input/extensions/digitizer/internal/decoder_impl.h"

#include <algorithm>
#include <string>

namespace GameWIP::Input::Extensions::Digitizer::Internal
{
    std::optional<FieldKind> fieldKind(Types::HidControlId identity) noexcept
    {
        if(identity.usagePage == 0x0D)
        {
            switch(identity.usage)
            {
            case 0x30:
                return FieldKind::Pressure;
            case 0x32:
                return FieldKind::InRange;
            case 0x42:
                return FieldKind::TipSwitch;
            case 0x47:
                return FieldKind::Confidence;
            case 0x48:
                return FieldKind::Width;
            case 0x49:
                return FieldKind::Height;
            case 0x51:
                return FieldKind::ContactIdentifier;
            case 0x56:
                return FieldKind::ScanTime;
            default:
                return std::nullopt;
            }
        }

        if(identity.usagePage == 0x01)
        {
            if(identity.usage == 0x30)
            {
                return FieldKind::X;
            }
            if(identity.usage == 0x31)
            {
                return FieldKind::Y;
            }
        }

        return std::nullopt;
    }

    bool isDigitizerMarker(FieldKind kind) noexcept
    {
        return kind != FieldKind::X && kind != FieldKind::Y && kind != FieldKind::ScanTime;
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

    std::string contactKey(ContactKey key, OutputKind output)
    {
        return "contact:" + std::to_string(key.collection) + ":" + std::to_string(key.component) + ":" +
               std::to_string(static_cast<std::uint8_t>(output));
    }

    std::string_view outputLabel(OutputKind output) noexcept
    {
        switch(output)
        {
        case OutputKind::Active:
            return "Active";
        case OutputKind::InRange:
            return "In Range";
        case OutputKind::Confidence:
            return "Confidence";
        case OutputKind::ContactIdentifier:
            return "Identifier";
        case OutputKind::Position:
            return "Position";
        case OutputKind::Pressure:
            return "Pressure";
        case OutputKind::Width:
            return "Width";
        case OutputKind::Height:
            return "Height";
        case OutputKind::Count:
            break;
        }
        return {};
    }

    std::string contactName(std::uint32_t displayIndex, OutputKind output)
    {
        std::string name = "Contact " + std::to_string(displayIndex) + " ";
        name.append(outputLabel(output));
        return name;
    }
} // namespace GameWIP::Input::Extensions::Digitizer::Internal
