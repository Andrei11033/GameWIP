/// @file element_descriptor.cpp
/// @brief Validates portable Input element descriptors.

#include "input/internal/helpers/element_descriptor.h"

#include "input/internal/value.h"

#include <cstddef>

namespace GameWIP::Input::Internal::Helpers
{
    bool validElementDescriptor(
        std::string_view name,
        const Types::ControlIdentity &identity,
        Types::ValueKind kind,
        Types::ReportingMode reporting,
        std::span<const Types::ComponentInfo> components) noexcept
    {
        if(name.empty() || kind == Types::ValueKind::None ||
           (identity.standard.has_value() && !identity.standard->isValid()) ||
           (identity.hid.has_value() && !identity.hid->isValid()) ||
           (reporting == Types::ReportingMode::Relative && kind == Types::ValueKind::Boolean) ||
           (reporting == Types::ReportingMode::Relative &&
            (kind == Types::ValueKind::QuaternionF32 || kind == Types::ValueKind::QuaternionF64 || kind == Types::ValueKind::Spatial)) ||
           (!components.empty() && components.size() != GameWIP::Input::Internal::componentCount(kind)))
        {
            return false;
        }

        for(std::size_t index = 0; index < components.size(); ++index)
        {
            if(components[index].index != index)
            {
                return false;
            }
        }

        return true;
    }
} // namespace GameWIP::Input::Internal::Helpers
