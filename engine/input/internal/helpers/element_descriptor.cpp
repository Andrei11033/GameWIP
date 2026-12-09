/// @file element_descriptor.cpp
/// @brief Validates portable Input element descriptors.

#include "input/internal/helpers/element_descriptor.h"

#include "input/internal/value.h"

#include <cstddef>

namespace GameWIP::Input::Internal::Helpers
{
    std::string_view elementDescriptorIssue(
        std::string_view name,
        const Types::ControlIdentity &identity,
        Types::ValueKind kind,
        Types::ReportingMode reporting,
        std::span<const Types::ComponentInfo> components) noexcept
    {
        if(name.empty())
        {
            return "the control name is empty";
        }
        if(kind == Types::ValueKind::None)
        {
            return "the control value kind is None";
        }
        if(identity.standard.has_value() && !identity.standard->isValid())
        {
            return "the standard control identity is invalid";
        }
        if(identity.hid.has_value() && !identity.hid->isValid())
        {
            return "the HID control identity is invalid";
        }
        if(reporting == Types::ReportingMode::Relative &&
           (kind == Types::ValueKind::QuaternionF32 || kind == Types::ValueKind::QuaternionF64 || kind == Types::ValueKind::Spatial))
        {
            return "quaternion and spatial controls cannot use relative reporting";
        }
        if(!components.empty() && components.size() != GameWIP::Input::Internal::componentCount(kind))
        {
            return "the component count does not match the control value kind";
        }

        for(std::size_t index = 0; index < components.size(); ++index)
        {
            if(components[index].index != index)
            {
                return "component indices are not sequential from zero";
            }
        }

        return {};
    }

    bool validElementDescriptor(
        std::string_view name,
        const Types::ControlIdentity &identity,
        Types::ValueKind kind,
        Types::ReportingMode reporting,
        std::span<const Types::ComponentInfo> components) noexcept
    {
        if(!elementDescriptorIssue(name, identity, kind, reporting, components).empty())
        {
            return false;
        }

        return true;
    }
} // namespace GameWIP::Input::Internal::Helpers
