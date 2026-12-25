/// @file synthetic.cpp
/// @brief Implements the deterministic virtual-device Input producer.

#include "input/internal/system_state.h"
#include "input/internal/results.h"
#include "input/internal/value.h"
#include "input/internal/backend_writer.h"
#include "input/synthetic.h"

#include "unicode/unicode.h"

#include <algorithm>
#include <new>
#include <utility>

namespace GameWIP::Input::Internal
{
    struct SyntheticSourceState
    {
        // Attached session
        System *system = nullptr;
        std::weak_ptr<void> systemLifetime{};
        std::uint64_t systemInstance = 0;
        bool attached = false;

        // Devices and controls owned by this source
        struct OwnedDevice
        {
            Types::DeviceId id{};
            std::string sourcePersistentKey{};
            std::vector<Types::ElementId> elements{};
        };
        std::vector<OwnedDevice> devices{};
    };
} // namespace GameWIP::Input::Internal

namespace GameWIP::Input::Synthetic
{

    namespace
    {
        using GameWIP::Status::Types::Code;

        [[nodiscard]] GameWIP::Status::Types::Status status(Code code) noexcept
        {
            return GameWIP::Status::Types::Status(code);
        }

        [[nodiscard]] bool ownsDevice(const Internal::SyntheticSourceState &source, const Internal::SystemState &state, Types::DeviceId id) noexcept
        {
            const Types::DeviceId current = state.resolveDeviceId(id);
            return std::any_of(
                source.devices.begin(),
                source.devices.end(),
                [&state, current](const auto &device)
                {
                    return state.resolveDeviceId(device.id) == current;
                });
        }

        [[nodiscard]] bool ownsElement(const Internal::SyntheticSourceState &source, const Internal::SystemState &state, Types::ElementId id) noexcept
        {
            id = state.resolveElementId(id);
            const Types::DeviceId device = state.resolveDeviceId(id.device);
            return std::any_of(
                source.devices.begin(),
                source.devices.end(),
                [&state, device, id](const auto &ownedDevice)
                {
                    if(state.resolveDeviceId(ownedDevice.id) != device)
                    {
                        return false;
                    }

                    return std::any_of(
                        ownedDevice.elements.begin(),
                        ownedDevice.elements.end(),
                        [&state, id](Types::ElementId ownedElement)
                        {
                            return state.resolveElementId(ownedElement) == id;
                        });
                });
        }

        [[nodiscard]] Types::Timestamp timestampOrNow(Types::Timestamp timestamp) noexcept
        {
            if(timestamp.receivedAt == Types::Clock::time_point{})
            {
                timestamp.receivedAt = Types::Clock::now();
            }
            return timestamp;
        }

        [[nodiscard]] Types::ComponentInfo defaultComponent(std::size_t index, std::string_view name)
        {
            return {
                .index = static_cast<std::uint8_t>(index),
                .name = std::string(name),
            };
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Source attachment lifecycle
    /// ------------------------------------------------------------

    Source::Source() noexcept
        : impl_(std::unique_ptr<Internal::SyntheticSourceState>(new (std::nothrow) Internal::SyntheticSourceState{}))
    {
    }

    Source::~Source() noexcept
    {
        if(impl_ != nullptr)
        {
            (void)detach();
        }
    }

    GameWIP::Status::Types::Result<void> Source::attach(System &system) noexcept
    {
        return Internal::result(attachStatus(system));
    }

    GameWIP::Status::Types::Result<void> Source::detach() noexcept
    {
        return Internal::result(detachStatus());
    }

    GameWIP::Status::Types::Result<Types::DeviceId> Source::addDevice(const Types::SyntheticDeviceDescription &description) noexcept
    {
        Types::DeviceId device{};
        GameWIP::Status::Types::Status operationStatus = addDeviceStatus(description, device);
        if(!operationStatus.ok())
        {
            return Internal::failedResult<Types::DeviceId>(std::move(operationStatus));
        }
        return GameWIP::Status::Types::Result<Types::DeviceId>::success(device);
    }

    GameWIP::Status::Types::Result<Types::ElementId> Source::findElement(Types::DeviceId device, std::string_view persistentKey) const noexcept
    {
        Types::ElementId element{};
        GameWIP::Status::Types::Status operationStatus = findElementStatus(device, persistentKey, element);
        if(!operationStatus.ok())
        {
            return Internal::failedResult<Types::ElementId>(std::move(operationStatus));
        }
        return GameWIP::Status::Types::Result<Types::ElementId>::success(element);
    }

    GameWIP::Status::Types::Result<void> Source::removeDevice(Types::DeviceId device) noexcept
    {
        return Internal::result(removeDeviceStatus(device));
    }

    GameWIP::Status::Types::Result<void> Source::setValue(Types::ElementId element, const Types::Value &value, Types::Timestamp when) noexcept
    {
        return Internal::result(setValueStatus(element, value, when));
    }

    GameWIP::Status::Types::Result<void> Source::setValue(
        Types::ElementId element,
        const Types::Value &value,
        Types::SurfaceId surface,
        Types::Timestamp when) noexcept
    {
        return Internal::result(publishValueOnSurface(element, value, std::nullopt, surface, when));
    }

    GameWIP::Status::Types::Result<void> Source::setAbsoluteValue(Types::ElementId element, const Types::Value &value, Types::Timestamp when) noexcept
    {
        return Internal::result(setAbsoluteValueStatus(element, value, when));
    }

    GameWIP::Status::Types::Result<void> Source::setAbsoluteValue(
        Types::ElementId element,
        const Types::Value &value,
        Types::SurfaceId surface,
        Types::Timestamp when) noexcept
    {
        return Internal::result(publishValueOnSurface(element, value, Types::ReportingMode::Absolute, surface, when));
    }

    GameWIP::Status::Types::Result<void> Source::addRelativeDelta(Types::ElementId element, const Types::Value &delta, Types::Timestamp when) noexcept
    {
        return Internal::result(addRelativeDeltaStatus(element, delta, when));
    }

    GameWIP::Status::Types::Result<void> Source::addRelativeDelta(
        Types::ElementId element,
        const Types::Value &delta,
        Types::SurfaceId surface,
        Types::Timestamp when) noexcept
    {
        return Internal::result(publishValueOnSurface(element, delta, Types::ReportingMode::Relative, surface, when));
    }

    GameWIP::Status::Types::Result<void> Source::repeat(Types::ElementId element, Types::Timestamp when) noexcept
    {
        return Internal::result(repeatStatus(element, when));
    }

    GameWIP::Status::Types::Result<void> Source::invalidate(Types::ElementId element, Types::Timestamp when) noexcept
    {
        return Internal::result(invalidateStatus(element, when));
    }

    GameWIP::Status::Types::Result<void> Source::invalidate(Types::ElementId element, Types::SurfaceId surface, Types::Timestamp when) noexcept
    {
        if(impl_ == nullptr)
        {
            return Internal::result(status(Code::OutOfMemory));
        }
        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return Internal::result(attachedStatus);
        }

        Internal::SystemState &state = *impl_->system->impl_;
        const Types::SurfaceId previousSurface = state.activeSurface;
        state.activeSurface = surface;
        const GameWIP::Status::Types::Status operationStatus = invalidateStatus(element, when);
        state.activeSurface = previousSurface;
        return Internal::result(operationStatus);
    }

    GameWIP::Status::Types::Result<void> Source::markDiscontinuity() noexcept
    {
        return Internal::result(markDiscontinuityStatus());
    }

    GameWIP::Status::Types::Result<void> Source::commitText(Types::SurfaceId surface, std::string_view utf8, Types::Timestamp when) noexcept
    {
        return Internal::result(commitTextStatus(surface, utf8, when));
    }

    GameWIP::Status::Types::Status Source::checkAttached() const noexcept
    {
        // Validate the source and session lifetime.
        if(impl_ == nullptr || !impl_->attached || impl_->system == nullptr)
        {
            return status(Code::NotOpen);
        }
        const std::shared_ptr<void> systemLifetime = impl_->systemLifetime.lock();
        if(systemLifetime == nullptr)
        {
            return status(Code::NotOpen);
        }

        // Reject a replaced session before checking thread ownership.
        if(!impl_->system->isOpen() || impl_->system->impl_ == nullptr || impl_->system->impl_->instance != impl_->systemInstance)
        {
            return status(Code::NotOpen);
        }

        if(impl_->system->impl_->sessionLifetime != systemLifetime)
        {
            return status(Code::NotOpen);
        }
        return impl_->system->ownedByCurrentThread() ? GameWIP::Status::Types::Status{} : status(Code::ResourceBusy);
    }

    GameWIP::Status::Types::Status Source::attachStatus(System &system) noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        // Clear stale ownership before attaching to another session.
        if(impl_->attached)
        {
            const GameWIP::Status::Types::Status attachedStatus = checkAttached();
            if(attachedStatus.ok())
            {
                return impl_->system == &system ? status(Code::AlreadyOpen) : status(Code::ResourceBusy);
            }

            if(attachedStatus.code() != Code::NotOpen)
            {
                return attachedStatus;
            }
            impl_->system = nullptr;
            impl_->systemLifetime.reset();
            impl_->systemInstance = 0;
            impl_->attached = false;
            impl_->devices.clear();
        }

        // Validate the target session and its owner thread.
        if(!system.isOpen())
        {
            return status(Code::NotOpen);
        }

        if(!system.ownedByCurrentThread())
        {
            return status(Code::ResourceBusy);
        }

        // Bind the source to the current session lifetime.
        impl_->system = &system;
        impl_->systemLifetime = system.impl_->sessionLifetime;
        impl_->systemInstance = system.impl_->instance;
        impl_->attached = true;
        return GameWIP::Status::Types::Status{};
    }

    GameWIP::Status::Types::Status Source::detachStatus() noexcept
    {
        if(impl_ == nullptr || !impl_->attached)
        {
            return GameWIP::Status::Types::Status{};
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            if(attachedStatus.code() == Code::NotOpen)
            {
                // The session is gone, so discard this source's stale binding.
                impl_->system = nullptr;
                impl_->systemLifetime.reset();
                impl_->systemInstance = 0;
                impl_->attached = false;
                impl_->devices.clear();
                return GameWIP::Status::Types::Status{};
            }
            return attachedStatus;
        }

        // Remove owned devices before clearing the live session binding.
        while(!impl_->devices.empty())
        {
            const GameWIP::Status::Types::Status removeStatus = removeDeviceStatus(impl_->devices.back().id);
            if(!removeStatus.ok())
            {
                return removeStatus;
            }
        }

        impl_->system = nullptr;
        impl_->systemLifetime.reset();
        impl_->systemInstance = 0;
        impl_->attached = false;
        return GameWIP::Status::Types::Status{};
    }

    /// ------------------------------------------------------------
    /// Synthetic device lifecycle
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status Source::addDeviceStatus(const Types::SyntheticDeviceDescription &description, Types::DeviceId &outDevice) noexcept
    {
        outDevice = {};

        // Validate the source and top-level descriptor.
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        if(description.name.empty() || description.persistentKey.empty() || description.elements.empty() ||
           description.identityConfidence > Types::IdentityConfidence::DeviceUnique)
        {
            return status(Code::InvalidArgument);
        }

        // Validate each element's identity, value layout, and key uniqueness.
        for(const Types::SyntheticElementDescription &descriptionElement : description.elements)
        {
            if(descriptionElement.name.empty() || descriptionElement.persistentKey.empty() || descriptionElement.kind == Types::ValueKind::None ||
               (descriptionElement.identity.standard.has_value() && !descriptionElement.identity.standard->isValid()) ||
               (descriptionElement.identity.hid.has_value() && !descriptionElement.identity.hid->isValid()) ||
               (descriptionElement.reporting == Types::ReportingMode::Relative &&
                (descriptionElement.kind == Types::ValueKind::QuaternionF32 || descriptionElement.kind == Types::ValueKind::QuaternionF64 ||
                 descriptionElement.kind == Types::ValueKind::Spatial)) ||
               (descriptionElement.kind == Types::ValueKind::Boolean && !descriptionElement.components.empty()))
            {
                return status(Code::InvalidArgument);
            }

            if(!descriptionElement.components.empty())
            {
                // Require component metadata to match the value shape and index order.
                const std::size_t expectedCount = Internal::componentCount(descriptionElement.kind);
                if(descriptionElement.components.size() != expectedCount)
                {
                    return status(Code::InvalidArgument);
                }

                for(std::size_t index = 0; index < descriptionElement.components.size(); ++index)
                {
                    if(descriptionElement.components[index].index != index)
                    {
                        return status(Code::InvalidArgument);
                    }
                }
            }

            // Persistent element keys must be unique within this device.
            for(const Types::SyntheticElementDescription &other : description.elements)
            {
                if(&descriptionElement != &other && descriptionElement.persistentKey == other.persistentKey)
                {
                    return status(Code::InvalidArgument);
                }
            }
        }

        Internal::SystemState &state = *impl_->system->impl_;

        try
        {
            // Reserve local ownership before registering the device.
            impl_->devices.reserve(impl_->devices.size() + 1);
            std::string sourcePersistentKey = "synthetic:" + description.persistentKey;

            Types::DeviceInfo device{
                .origin = Types::DeviceOrigin::Virtual,
                .name = description.name,
                .manufacturer = "GameWIP",
                .persistentKey = description.persistentKey,
                .identityConfidence = description.identityConfidence,
                .connected = true,
                .sources = {{
                    .backend = Types::BackendKind::Synthetic,
                    .backendName = "Synthetic",
                    .active = true,
                    .persistentKey = sourcePersistentKey,
                }},
            };
            device.elements.reserve(description.elements.size());

            for(const Types::SyntheticElementDescription &descriptionElement : description.elements)
            {
                Types::ElementInfo element{
                    .name = descriptionElement.name,
                    .persistentKey = descriptionElement.persistentKey,
                    .identity = descriptionElement.identity,
                    .categories = descriptionElement.categories,
                    .controlKind = descriptionElement.controlKind,
                    .kind = descriptionElement.kind,
                    .reporting = descriptionElement.reporting,
                    .components = descriptionElement.components,
                    .authoritativeBackend = Types::BackendKind::Synthetic,
                    .provenance = Types::ValueProvenance::Synthetic,
                };

                if(element.components.empty())
                {
                    const std::size_t count = Internal::componentCount(element.kind);
                    element.components.reserve(count);
                    for(std::size_t index = 0; index < count; ++index)
                    {
                        element.components.push_back(defaultComponent(index, element.name));
                    }
                }

                device.elements.push_back(std::move(element));
            }

            Internal::SyntheticSourceState::OwnedDevice ownedDevice{};
            ownedDevice.sourcePersistentKey = std::move(sourcePersistentKey);
            ownedDevice.elements.reserve(device.elements.size());

            // Register the descriptor and retain its runtime identity.
            const auto registerResult = Internal::BackendWriter{state}.registerDevice(device, Types::EventCause::Synthesized);
            if(!registerResult.ok())
            {
                return registerResult.status();
            }

            ownedDevice.id = registerResult.value();
            for(const Types::ElementInfo &element : device.elements)
            {
                ownedDevice.elements.push_back(element.id);
            }

            const Types::DeviceId deviceId = ownedDevice.id;
            impl_->devices.push_back(std::move(ownedDevice));
            outDevice = deviceId;
            Internal::processDecodersImmediately(state);
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            return status(Code::OutOfMemory);
        }
    }

    GameWIP::Status::Types::Status Source::removeDeviceStatus(Types::DeviceId device) noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        Internal::SystemState &state = *impl_->system->impl_;
        if(!ownsDevice(*impl_, state, device))
        {
            return status(Code::NotFound);
        }
        const auto owned = std::find_if(
            impl_->devices.begin(),
            impl_->devices.end(),
            [device](const auto &entry)
            {
                return entry.id == device;
            });
        if(owned == impl_->devices.end())
        {
            return status(Code::NotFound);
        }

        const Types::DeviceId currentId = state.resolveDeviceId(device);
        const std::size_t deviceIndex = state.findDeviceIndex(currentId);
        if(deviceIndex == state.devices.size())
        {
            return status(Code::NotFound);
        }
        const auto source = std::find_if(
            state.devices[deviceIndex].sources.begin(),
            state.devices[deviceIndex].sources.end(),
            [&owned](const Types::SourceInfo &candidate)
            {
                return candidate.backend == Types::BackendKind::Synthetic && candidate.persistentKey == owned->sourcePersistentKey;
            });
        if(source == state.devices[deviceIndex].sources.end())
        {
            return status(Code::NotFound);
        }

        const std::size_t sourceIndex = static_cast<std::size_t>(source - state.devices[deviceIndex].sources.begin());
        const auto removeResult = Internal::BackendWriter{state}.removeSource(currentId, sourceIndex, Types::EventCause::Disconnected);
        if(!removeResult.ok())
        {
            return removeResult;
        }

        impl_->devices.erase(owned);
        Internal::processDecodersImmediately(state);
        return {};
    }

    GameWIP::Status::Types::Status Source::findElementStatus(Types::DeviceId device, std::string_view persistentKey, Types::ElementId &outElement)
        const noexcept
    {
        outElement = {};
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }
        if(persistentKey.empty())
        {
            return status(Code::InvalidArgument);
        }

        const Internal::SystemState &state = *impl_->system->impl_;
        const Types::DeviceId resolvedDevice = state.resolveDeviceId(device);
        const auto owned = std::find_if(
            impl_->devices.begin(),
            impl_->devices.end(),
            [&state, resolvedDevice](const Internal::SyntheticSourceState::OwnedDevice &candidate)
            {
                return state.resolveDeviceId(candidate.id) == resolvedDevice;
            });
        if(owned == impl_->devices.end())
        {
            return status(Code::NotFound);
        }

        const auto element = std::find_if(
            owned->elements.begin(),
            owned->elements.end(),
            [&state, persistentKey](Types::ElementId candidate)
            {
                const Types::ElementInfo *info = state.findElement(candidate);
                return info != nullptr && info->persistentKey == persistentKey;
            });
        if(element == owned->elements.end())
        {
            return status(Code::NotFound);
        }

        outElement = *element;
        return {};
    }

    /// ------------------------------------------------------------
    /// Synthetic state and event publication
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status Source::setValueStatus(Types::ElementId element, const Types::Value &value, Types::Timestamp when) noexcept
    {
        return publishValue(element, value, std::nullopt, when);
    }

    GameWIP::Status::Types::Status Source::setAbsoluteValueStatus(Types::ElementId element, const Types::Value &value, Types::Timestamp when) noexcept
    {
        return publishValue(element, value, Types::ReportingMode::Absolute, when);
    }

    GameWIP::Status::Types::Status Source::addRelativeDeltaStatus(Types::ElementId element, const Types::Value &delta, Types::Timestamp when) noexcept
    {
        return publishValue(element, delta, Types::ReportingMode::Relative, when);
    }

    GameWIP::Status::Types::Status Source::publishValue(
        Types::ElementId element,
        const Types::Value &value,
        std::optional<Types::ReportingMode> expectedReporting,
        Types::Timestamp when) noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        Internal::SystemState &state = *impl_->system->impl_;
        // Resolve ownership, descriptor metadata, and current state.
        if(!ownsElement(*impl_, state, element))
        {
            return status(Code::NotFound);
        }
        const Types::ElementInfo *info = state.findElement(element);
        if(info == nullptr)
        {
            return status(Code::NotFound);
        }

        if(expectedReporting.has_value() && info->reporting != *expectedReporting)
        {
            return status(Code::InvalidArgument);
        }

        if(!Internal::hasValueKind(value, info->kind))
        {
            return status(Code::InvalidArgument);
        }

        return Internal::BackendWriter{state}
            .report(element, value, info->reporting == Types::ReportingMode::Relative, timestampOrNow(when), Types::EventCause::Synthesized, true);
    }

    GameWIP::Status::Types::Status Source::publishValueOnSurface(
        Types::ElementId element,
        const Types::Value &value,
        std::optional<Types::ReportingMode> expectedReporting,
        Types::SurfaceId surface,
        Types::Timestamp when) noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        Internal::SystemState &state = *impl_->system->impl_;
        const Types::SurfaceId previousSurface = state.activeSurface;
        state.activeSurface = surface;
        const GameWIP::Status::Types::Status operationStatus = publishValue(element, value, expectedReporting, when);
        state.activeSurface = previousSurface;
        return operationStatus;
    }

    GameWIP::Status::Types::Status Source::repeatStatus(Types::ElementId element, Types::Timestamp when) noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        Internal::SystemState &state = *impl_->system->impl_;
        if(!ownsElement(*impl_, state, element))
        {
            return status(Code::NotFound);
        }
        if(state.findElement(element) == nullptr)
        {
            return status(Code::NotFound);
        }

        const std::size_t stateIndex = state.findStateIndex(element);
        if(stateIndex == state.states.size() || state.states[stateIndex].validity != Types::ValueValidity::Valid)
        {
            return status(Code::InvalidArgument);
        }

        Types::ElementState &elementState = state.states[stateIndex];
        ++elementState.repeatCount;
        elementState.lastObservation = timestampOrNow(when);
        state.appendEvent({
            .timestamp = elementState.lastObservation,
            .kind = Types::EventKind::ElementRepeated,
            .cause = Types::EventCause::Synthesized,
            .data =
                Types::ElementEvent{
                    .id = element,
                    .value = elementState.value,
                    .previousValue = elementState.value,
                    .previousKnown = true,
                },
        });
        return GameWIP::Status::Types::Status{};
    }

    GameWIP::Status::Types::Status Source::invalidateStatus(Types::ElementId element, Types::Timestamp when) noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        Internal::SystemState &state = *impl_->system->impl_;
        if(!ownsElement(*impl_, state, element))
        {
            return status(Code::NotFound);
        }
        return Internal::BackendWriter{state}.invalidate(element, timestampOrNow(when), Types::EventCause::Synthesized);
    }

    GameWIP::Status::Types::Status Source::markDiscontinuityStatus() noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        Internal::SystemState &state = *impl_->system->impl_;
        Internal::BackendWriter{state}.markDiscontinuity();
        return {};
    }

    /// ------------------------------------------------------------
    /// Synthetic text publication
    /// ------------------------------------------------------------

    GameWIP::Status::Types::Status Source::commitTextStatus(Types::SurfaceId surface, std::string_view utf8, Types::Timestamp when) noexcept
    {
        if(impl_ == nullptr)
        {
            return status(Code::OutOfMemory);
        }

        const GameWIP::Status::Types::Status attachedStatus = checkAttached();
        if(!attachedStatus.ok())
        {
            return attachedStatus;
        }

        if(!impl_->system->impl_->textEnabled)
        {
            return status(Code::Unsupported);
        }

        if(surface.value == 0)
        {
            return status(Code::InvalidArgument);
        }

        if(Unicode::Utf8::validate(utf8).outcome != Unicode::Types::ValidationOutcome::Valid)
        {
            return status(Code::EncodingFailed);
        }

        // Enforce the pending-text byte limit before copying the payload.
        Internal::SystemState &state = *impl_->system->impl_;
        if(state.pendingTextUtf8.size() > state.configuration.maximumPendingTextBytes ||
           utf8.size() > state.configuration.maximumPendingTextBytes - state.pendingTextUtf8.size())
        {
            state.pendingDiscontinuity = true;
            return status(Code::SizeLimitExceeded);
        }

        try
        {
            Types::Event event{
                .timestamp = timestampOrNow(when),
                .kind = Types::EventKind::TextCommitted,
                .cause = Types::EventCause::Synthesized,
                .data =
                    Types::TextEvent{
                        .utf8 = std::string(utf8),
                    },
                .surface = surface,
            };
            state.pendingTextUtf8.append(utf8);
            state.appendEvent(std::move(event));
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            return status(Code::OutOfMemory);
        }
    }
} // namespace GameWIP::Input::Synthetic
