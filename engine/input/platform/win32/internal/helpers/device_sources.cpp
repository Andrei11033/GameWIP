/// @file device_sources.cpp
/// @brief Shared Win32 device and element registration.

#include "input/platform/win32/internal/device_helpers.h"
#include "input/platform/win32/internal/device_registration.h"
#include "input/platform/win32/internal/keyboard_mapping.h"
#include "input/internal/helpers/backend_writer_helpers.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GameWIP::Input::Platform::Win32
{
    /// ------------------------------------------------------------
    /// Standard control registration
    /// ------------------------------------------------------------

    static void addKeyboardElements(SystemState &state, Types::DeviceInfo &device, DeviceBinding &binding)
    {
        constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 4> keyboardUsageRanges = {
            std::pair{0x04U, 0x31U},
            std::pair{0x33U, 0x63U},
            std::pair{0x65U, 0x65U},
            std::pair{0xE0U, 0xE7U}};
        for(const auto &[firstUsage, lastUsage] : keyboardUsageRanges)
        {
            for(std::uint32_t usage = firstUsage; usage <= lastUsage; ++usage)
            {
                const Types::StandardId standard{Types::StandardDomain::Keyboard, usage};
                const std::string name = usage == 0x65U ? "Application/Menu" : "Keyboard Usage " + std::to_string(usage);
                addElement(
                    state,
                    device,
                    binding,
                    name,
                    standardKey(standard),
                    standard,
                    Types::ValueKind::Boolean,
                    Types::ReportingMode::Absolute,
                    {},
                    ElementRole::Standard,
                    Types::ControlCategory::Key);
                binding.elements.back().nativeIndex = usage;
            }
        }
    }

    static void addMouseElements(SystemState &state, Types::DeviceInfo &device, DeviceBinding &binding)
    {
        const std::array<std::pair<Types::StandardId, std::string_view>, 5> buttons{
            {{Standard::Mouse::Left, "Left Button"},
             {Standard::Mouse::Right, "Right Button"},
             {Standard::Mouse::Middle, "Middle Button"},
             {Standard::Mouse::X1, "X1 Button"},
             {Standard::Mouse::X2, "X2 Button"}}};
        for(const auto &[standard, buttonName] : buttons)
        {
            addElement(
                state,
                device,
                binding,
                std::string(buttonName),
                standardKey(standard),
                standard,
                Types::ValueKind::Boolean,
                Types::ReportingMode::Absolute,
                {},
                ElementRole::Standard,
                Types::ControlCategory::Button);
        }

        addElement(
            state,
            device,
            binding,
            "Movement",
            "mouse:movement",
            Standard::Mouse::Movement,
            Types::ValueKind::Vector2I64,
            Types::ReportingMode::Relative,
            {component(0, "X", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel)),
             component(1, "Y", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel))},
            ElementRole::MouseMovement,
            Types::ControlCategory::Axis);
        addElement(
            state,
            device,
            binding,
            "Wheel",
            "mouse:wheel",
            Standard::Mouse::Wheel,
            Types::ValueKind::Vector2F32,
            Types::ReportingMode::Relative,
            {component(0, "Vertical", numericInfo(Types::NumericStorage::Signed16, {}, {}, Types::Unit::Count)),
             component(1, "Horizontal", numericInfo(Types::NumericStorage::Signed16, {}, {}, Types::Unit::Count))},
            ElementRole::MouseWheel,
            Types::ControlCategory::Wheel);
    }

    static void addPointerElements(SystemState &state, Types::DeviceInfo &device, DeviceBinding &binding)
    {
        addElement(
            state,
            device,
            binding,
            "Position",
            "pointer:position",
            Standard::Pointer::Position,
            Types::ValueKind::Vector2I64,
            Types::ReportingMode::Absolute,
            {component(0, "X", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel)),
             component(1, "Y", numericInfo(Types::NumericStorage::Signed32, {}, {}, Types::Unit::Pixel))},
            ElementRole::PointerPosition,
            Types::ControlCategory::Axis);
    }

    static void addGamepadElements(SystemState &state, Types::DeviceInfo &device, DeviceBinding &binding)
    {
        const std::array<std::pair<Types::StandardId, std::string_view>, 14> buttons{
            {{Standard::Gamepad::South, "South"},
             {Standard::Gamepad::East, "East"},
             {Standard::Gamepad::West, "West"},
             {Standard::Gamepad::North, "North"},
             {Standard::Gamepad::DpadUp, "Dpad Up"},
             {Standard::Gamepad::DpadDown, "Dpad Down"},
             {Standard::Gamepad::DpadLeft, "Dpad Left"},
             {Standard::Gamepad::DpadRight, "Dpad Right"},
             {Standard::Gamepad::LeftShoulder, "Left Shoulder"},
             {Standard::Gamepad::RightShoulder, "Right Shoulder"},
             {Standard::Gamepad::Back, "Back"},
             {Standard::Gamepad::Start, "Start"},
             {Standard::Gamepad::LeftStickButton, "Left Stick Button"},
             {Standard::Gamepad::RightStickButton, "Right Stick Button"}}};
        for(const auto &[standard, buttonName] : buttons)
        {
            addElement(
                state,
                device,
                binding,
                std::string(buttonName),
                standardKey(standard),
                standard,
                Types::ValueKind::Boolean,
                Types::ReportingMode::Absolute,
                {},
                ElementRole::Standard,
                Types::ControlCategory::Button);
        }

        addElement(
            state,
            device,
            binding,
            "Left Stick",
            "gamepad:left-stick",
            Standard::Gamepad::LeftStick,
            Types::ValueKind::Vector2F32,
            Types::ReportingMode::Absolute,
            {component(0, "X", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend)),
             component(1, "Y", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend))},
            ElementRole::LeftStick,
            Types::ControlCategory::Axis);
        addElement(
            state,
            device,
            binding,
            "Right Stick",
            "gamepad:right-stick",
            Standard::Gamepad::RightStick,
            Types::ValueKind::Vector2F32,
            Types::ReportingMode::Absolute,
            {component(0, "X", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend)),
             component(1, "Y", numericInfo(Types::NumericStorage::Signed16, -1.0F, 1.0F, Types::Unit::NormalizedByBackend))},
            ElementRole::RightStick,
            Types::ControlCategory::Axis);
        addElement(
            state,
            device,
            binding,
            "Left Trigger",
            "gamepad:left-trigger",
            Standard::Gamepad::LeftTrigger,
            Types::ValueKind::Float32,
            Types::ReportingMode::Absolute,
            {component(0, "Value", numericInfo(Types::NumericStorage::Unsigned8, 0.0F, 1.0F, Types::Unit::NormalizedByBackend))},
            ElementRole::Trigger,
            Types::ControlCategory::Axis);
        addElement(
            state,
            device,
            binding,
            "Right Trigger",
            "gamepad:right-trigger",
            Standard::Gamepad::RightTrigger,
            Types::ValueKind::Float32,
            Types::ReportingMode::Absolute,
            {component(0, "Value", numericInfo(Types::NumericStorage::Unsigned8, 0.0F, 1.0F, Types::Unit::NormalizedByBackend))},
            ElementRole::Trigger,
            Types::ControlCategory::Axis);
    }

    /// ------------------------------------------------------------
    /// Element and device registration
    /// ------------------------------------------------------------

    Types::ElementId addElement(
        SystemState &state,
        Types::DeviceInfo &device,
        DeviceBinding &binding,
        std::string name,
        std::string key,
        std::optional<Types::StandardId> standard,
        Types::ValueKind kind,
        Types::ReportingMode reporting,
        std::vector<Types::ComponentInfo> components,
        ElementRole role,
        Types::ControlCategory categories,
        std::optional<Types::HidControlId> hid)
    {
        std::string sourcePrefix;
        const auto source = std::find_if(
            device.sources.begin(),
            device.sources.end(),
            [&binding](const Types::SourceInfo &candidate)
            {
                return candidate.backend == binding.sourceBackend && candidate.persistentKey == binding.sourcePersistentKey;
            });
        if(source != device.sources.end() && !source->persistentKey.empty())
        {
            sourcePrefix = source->persistentKey + ":";
            if(!key.starts_with(sourcePrefix))
            {
                key.insert(0, sourcePrefix);
            }
        }

        if(!hid.has_value() && standard.has_value())
        {
            if(standard->domain == Types::StandardDomain::Keyboard)
            {
                hid = Types::HidControlId{.usagePage = 0x07, .usage = standard->code};
            }
            else if(standard->domain == Types::StandardDomain::Mouse && standard->code <= 0x05)
            {
                hid = Types::HidControlId{.usagePage = 0x09, .usage = standard->code};
            }
        }

        const Types::ControlIdentity identity{.standard = standard, .hid = hid};
        if(identity.isValid())
        {
            const Types::BackendKind bindingBackend = binding.sourceBackend;
            const auto existing = std::find_if(
                device.elements.begin(),
                device.elements.end(),
                [&identity, &sourcePrefix, bindingBackend](const Types::ElementInfo &candidate)
                {
                    const bool sameSource = sourcePrefix.empty() || candidate.persistentKey.starts_with(sourcePrefix);
                    if(!sameSource)
                    {
                        return false;
                    }

                    if(candidate.identity == identity && candidate.authoritativeBackend == bindingBackend)
                    {
                        return true;
                    }

                    return false;
                });
            if(existing != device.elements.end())
            {
                binding.elements.push_back({
                    .id = existing->id,
                    .role = role,
                    .standard = standard.value_or(Types::StandardId{}),
                    .hid = hid.value_or(Types::HidControlId{}),
                });
                return existing->id;
            }
        }

        const Types::ElementId id{binding.id, state.nextElementSlot++, 1};
        device.elements.push_back({
            .id = id,
            .name = std::move(name),
            .persistentKey = std::move(key),
            .identity = Types::ControlIdentity{.standard = standard, .hid = hid},
            .categories = categories,
            .controlKind = Types::controlKindFromCategories(categories),
            .kind = kind,
            .reporting = reporting,
            .components = std::move(components),
            .authoritativeBackend = binding.sourceBackend,
            .provenance = binding.provenance,
            .nameBackend = binding.sourceBackend,
        });
        state.appendElementState({
            .id = id,
            .reporting = reporting,
            .value = Internal::zeroValue(kind),
            .validity = Types::ValueValidity::Unknown,
        });
        binding.elements.push_back({
            .id = id,
            .role = role,
            .standard = standard.value_or(Types::StandardId{}),
            .hid = hid.value_or(Types::HidControlId{}),
        });
        return id;
    }

    GameWIP::Status::Types::Status findOrAddKeyboardElement(
        SystemState &state,
        DeviceBinding &binding,
        std::uint32_t usage,
        ElementBinding *&outElement) noexcept
    {
        using GameWIP::Status::Types::Status;

        outElement = nullptr;
        if(usage == 0)
        {
            return Status(Code::InvalidArgument);
        }

        const std::optional<Types::StandardId> standard =
            isStandardKeyboardUsage(usage) ? std::optional<Types::StandardId>{Types::StandardId{Types::StandardDomain::Keyboard, usage}}
                                           : std::nullopt;
        if(standard.has_value())
        {
            if(ElementBinding *element = standardElement(binding, *standard); element != nullptr)
            {
                outElement = element;
                return {};
            }
        }

        const Types::HidControlId hid{.usagePage = 0x07, .usage = usage};
        if(ElementBinding *element = findHidElement(binding, hid); element != nullptr)
        {
            outElement = element;
            return {};
        }

        const std::size_t deviceIndex = state.findDeviceIndex(binding.id);
        if(deviceIndex == state.devices.size())
        {
            return Status(Code::NotFound);
        }

        Types::DeviceInfo &descriptor = state.devices[deviceIndex];
        const std::size_t initialDescriptorElementCount = descriptor.elements.size();
        const std::size_t initialBindingElementCount = binding.elements.size();
        const std::size_t initialStateCount = state.states.size();
        const std::size_t initialSuppressionCount = state.elementSuppressionCounts.size();
        const std::size_t initialEventCount = state.pendingEvents.size();
        const std::uint32_t initialElementSlot = state.nextElementSlot;
        const std::uint64_t initialDeviceRevision = state.deviceRevision;
        const std::uint64_t initialDescriptorRevision = descriptor.descriptorRevision;
        const std::uint64_t initialNextSequence = state.nextSequence;
        const std::uint64_t initialDroppedEvents = state.pendingDroppedEvents;
        const bool initialDiscontinuity = state.pendingDiscontinuity;
        const Types::Health initialHealth = state.health;

        const auto rollback = [&] noexcept
        {
            descriptor.elements.resize(initialDescriptorElementCount);
            binding.elements.resize(initialBindingElementCount);
            state.states.resize(initialStateCount);
            state.elementSuppressionCounts.resize(initialSuppressionCount);
            state.pendingEvents.resize(initialEventCount);
            state.nextElementSlot = initialElementSlot;
            state.deviceRevision = initialDeviceRevision;
            descriptor.descriptorRevision = initialDescriptorRevision;
            state.nextSequence = initialNextSequence;
            state.pendingDroppedEvents = initialDroppedEvents;
            state.pendingDiscontinuity = initialDiscontinuity;
            state.health = initialHealth;
        };

        try
        {
            const Types::ElementId id = addElement(
                state,
                descriptor,
                binding,
                "Keyboard HID Usage " + std::to_string(usage),
                standard.has_value() ? standardKey(*standard) : "control:7:" + std::to_string(usage),
                standard,
                Types::ValueKind::Boolean,
                Types::ReportingMode::Absolute,
                {},
                ElementRole::Standard,
                Types::ControlCategory::Key,
                hid);

            if(descriptor.elements.size() != initialDescriptorElementCount)
            {
                descriptor.descriptorRevision = ++state.deviceRevision;
                state.appendEvent({
                    .timestamp = now(),
                    .kind = Types::EventKind::DeviceChanged,
                    .cause = Types::EventCause::SourceChanged,
                    .data = Types::DeviceEvent{binding.id, descriptor.descriptorRevision},
                });
            }

            const auto element = std::find_if(
                binding.elements.begin(),
                binding.elements.end(),
                [id](const ElementBinding &candidate)
                {
                    return candidate.id == id;
                });
            if(element == binding.elements.end())
            {
                rollback();
                return Status(Code::InvalidData);
            }

            outElement = &(*element);
            return {};
        }
        catch(const std::bad_alloc &)
        {
            rollback();
            return Status(Code::OutOfMemory);
        }
        catch(...)
        {
            rollback();
            return Status(Code::Unknown);
        }
    }

    void addDevice(
        SystemState &state,
        DeviceRegistry &registry,
        Types::DeviceCategory category,
        std::uint32_t slot,
        std::string name,
        std::string manufacturer,
        bool connected,
        Types::SourceInfo source,
        std::string_view logicalPersistentKey,
        Types::IdentityConfidence logicalIdentityConfidence,
        Types::DeviceOrigin origin,
        Types::DeviceCategory standardControls,
        Types::ValueProvenance provenance)
    {
        DeviceRegistrationRollback transaction{state, registry};

        try
        {
            // Fill in source metadata needed for grouping.
            source.categories |= category;
            if(source.deviceName.empty())
            {
                source.deviceName = name;
            }
            source.active = connected;

            // Resolve the identity used to group backend sources.
            const std::string_view deviceIdentity = logicalPersistentKey.empty() ? std::string_view{source.persistentKey} : logicalPersistentKey;
            const Types::IdentityConfidence deviceIdentityConfidence =
                logicalIdentityConfidence == Types::IdentityConfidence::None ? source.identityConfidence : logicalIdentityConfidence;

            // Find or create the shared logical device.
            Types::DeviceInfo *descriptor = findLogicalDevice(state, deviceIdentity);
            const bool newLogicalDevice = descriptor == nullptr;
            const bool logicalWasConnected = descriptor != nullptr && descriptor->connected;

            if(!newLogicalDevice)
            {
                transaction.saveMergedDevice(*descriptor);
            }

            // Create or update the logical descriptor and source binding.
            const Types::DeviceId logicalId = newLogicalDevice ? Types::DeviceId{state.instance, state.nextDeviceSlot++, 1} : descriptor->id;
            DeviceBinding binding{
                .categories = source.categories,
                .nativeSlot = slot,
                .id = logicalId,
                .connected = connected,
                .sourceBackend = source.backend,
                .provenance = provenance,
                .sourcePersistentKey = source.persistentKey,
            };
            if(newLogicalDevice)
            {
                Types::DeviceInfo nextDescriptor{
                    .id = binding.id,
                    .origin = origin,
                    .name = std::move(name),
                    .manufacturer = std::move(manufacturer),
                    .persistentKey = std::string(deviceIdentity),
                    .identityConfidence = deviceIdentityConfidence,
                    .vendorId = source.vendorId,
                    .productId = source.productId,
                    .categories = source.categories,
                    .connected = connected,
                    .descriptorRevision = ++state.deviceRevision,
                    .sources = {source},
                };
                state.devices.push_back(std::move(nextDescriptor));
                descriptor = &state.devices.back();
            }
            else
            {
                descriptor->sources.push_back(std::move(source));
                const Types::SourceInfo &registeredSource = descriptor->sources.back();
                descriptor->categories |= registeredSource.categories;
                if(static_cast<unsigned int>(registeredSource.identityConfidence) > static_cast<unsigned int>(descriptor->identityConfidence))
                {
                    descriptor->identityConfidence = registeredSource.identityConfidence;
                }

                if(static_cast<unsigned int>(deviceIdentityConfidence) > static_cast<unsigned int>(descriptor->identityConfidence))
                {
                    descriptor->identityConfidence = deviceIdentityConfidence;
                }

                if(!descriptor->vendorId.has_value())
                {
                    descriptor->vendorId = registeredSource.vendorId;
                }

                if(!descriptor->productId.has_value())
                {
                    descriptor->productId = registeredSource.productId;
                }

                if(descriptor->manufacturer.empty() && !manufacturer.empty())
                {
                    descriptor->manufacturer = std::move(manufacturer);
                }
                descriptor->connected = descriptor->connected || connected;
                descriptor->descriptorRevision = ++state.deviceRevision;
            }
            descriptor->name = std::string(Internal::Helpers::preferredDeviceName(state, descriptor->sources, descriptor->name));

            // Add the controls reported by this backend.
            if(Types::hasCategory(standardControls, Types::DeviceCategory::Keyboard))
            {
                addKeyboardElements(state, *descriptor, binding);
            }

            if(Types::hasCategory(standardControls, Types::DeviceCategory::Mouse))
            {
                addMouseElements(state, *descriptor, binding);
            }

            if(Types::hasCategory(standardControls, Types::DeviceCategory::Pointer))
            {
                addPointerElements(state, *descriptor, binding);
            }

            if(Types::hasCategory(standardControls, Types::DeviceCategory::GameController))
            {
                addGamepadElements(state, *descriptor, binding);
            }

            // Attach the source binding and publish the device change.
            registry.devices.push_back(std::move(binding));
            publishDeviceRegistration(state, *descriptor, newLogicalDevice, logicalWasConnected, connected);
        }
        catch(...)
        {
            transaction.restore();
            throw;
        }
    }
} // namespace GameWIP::Input::Platform::Win32
