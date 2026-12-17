/// @file elements.cpp
/// @brief Registers and removes portable Input controls.

#include "input/internal/backend_writer.h"
#include "input/internal/system_state.h"
#include "input/internal/helpers/backend_writer_helpers.h"
#include "input/internal/helpers/element_descriptor.h"
#include "input/internal/value.h"

#include <algorithm>
#include <new>
#include <utility>

namespace GameWIP::Input::Internal
{
    namespace
    {
        using GameWIP::Status::Types::Status;
        using StatusCode = GameWIP::Status::Types::Code;
    } // namespace

    GameWIP::Status::Types::Result<Types::ElementId> BackendWriter::registerElement(
        Types::DeviceId deviceId,
        Types::ElementInfo &element,
        Types::EventCause cause) noexcept
    {
        using ElementResult = GameWIP::Status::Types::Result<Types::ElementId>;

        // Validate metadata and resolve the target device.
        if(state_ == nullptr || !state_->open)
        {
            return ElementResult::failure(Status(StatusCode::NotOpen));
        }

        if(!Helpers::validElementDescriptor(element.name, element.identity, element.kind, element.reporting, element.components) ||
           !Types::validControlCategories(element.categories) || !Types::validControlKind(element.controlKind))
        {
            return ElementResult::failure(Status(StatusCode::InvalidArgument));
        }

        if(element.controlKind == Types::ControlKind::Unknown)
        {
            element.controlKind = Types::controlKindFromCategories(element.categories);
        }

        deviceId = state_->resolveDeviceId(deviceId);
        const std::size_t deviceIndex = state_->findDeviceIndex(deviceId);
        if(deviceIndex == state_->devices.size())
        {
            return ElementResult::failure(Status(StatusCode::NotFound));
        }

        Types::DeviceInfo &device = state_->devices[deviceIndex];

        // Update an existing persistent control without changing its ID.
        if(!element.persistentKey.empty())
        {
            const auto existing = std::find_if(
                device.elements.begin(),
                device.elements.end(),
                [&element](const auto &candidate)
                {
                    return candidate.persistentKey == element.persistentKey;
                });
            if(existing != device.elements.end())
            {
                if(existing->kind != element.kind || existing->reporting != element.reporting)
                {
                    return ElementResult::failure(Status(StatusCode::InvalidArgument));
                }

                try
                {
                    Types::ElementInfo updated = element;
                    updated.id = existing->id;
                    updated.identity = Helpers::mergeControlIdentity(existing->identity, updated.identity);
                    updated.categories |= existing->categories;
                    updated.controlKind = Types::mergeControlKinds(existing->controlKind, updated.controlKind);
                    if(updated.controlKind == Types::ControlKind::Unknown)
                    {
                        updated.controlKind = Types::controlKindFromCategories(updated.categories);
                    }
                    const Types::BackendKind candidateNameBackend = Helpers::controlNameBackend(updated);
                    if(!Helpers::controlNameBackendWins(*state_, candidateNameBackend, Helpers::controlNameBackend(*existing)))
                    {
                        updated.name = existing->name;
                        updated.nameBackend = existing->nameBackend;
                    }
                    else
                    {
                        updated.nameBackend = candidateNameBackend;
                    }

                    const bool changed = existing->name != updated.name || existing->nameBackend != updated.nameBackend ||
                                         existing->identity != updated.identity || existing->authoritativeBackend != updated.authoritativeBackend ||
                                         existing->categories != updated.categories || existing->controlKind != updated.controlKind ||
                                         existing->provenance != updated.provenance || existing->decoder != updated.decoder ||
                                         !Helpers::sameComponents(existing->components, updated.components);
                    if(changed)
                    {
                        *existing = std::move(updated);
                        const std::uint64_t revision = ++state_->deviceRevision;
                        device.descriptorRevision = revision;
                        state_->appendEvent({
                            .kind = Types::EventKind::DeviceChanged,
                            .cause = cause,
                            .data = Types::DeviceEvent{device.id, revision},
                        });
                    }
                    element.id = existing->id;
                    return ElementResult::success(element.id);
                }
                catch(const std::bad_alloc &)
                {
                    return ElementResult::failure(Status(StatusCode::OutOfMemory));
                }
            }
        }

        try
        {
            // Add a new control and its unknown initial state.
            if(state_->nextElementSlot == 0)
            {
                return ElementResult::failure(Status(StatusCode::SizeLimitExceeded));
            }

            const Types::ElementId id{device.id, state_->nextElementSlot, 1};
            if(element.nameBackend == Types::BackendKind::Synthetic)
            {
                element.nameBackend = element.authoritativeBackend;
            }
            Types::ElementState initialState{
                .id = id,
                .reporting = element.reporting,
                .value = zeroValue(element.kind),
                .validity = Types::ValueValidity::Unknown,
            };

            device.elements.reserve(device.elements.size() + 1);
            state_->states.reserve(state_->states.size() + 1);

            element.id = id;
            device.elements.push_back(element);
            state_->appendElementState(initialState);
            ++state_->nextElementSlot;

            const std::uint64_t revision = ++state_->deviceRevision;
            device.descriptorRevision = revision;

            // Publish the descriptor change after the state is ready.
            state_->appendEvent({
                .kind = Types::EventKind::DeviceChanged,
                .cause = cause,
                .data = Types::DeviceEvent{device.id, revision},
            });

            return ElementResult::success(id);
        }
        catch(const std::bad_alloc &)
        {
            return ElementResult::failure(Status(StatusCode::OutOfMemory));
        }
    }

    Status BackendWriter::removeElement(Types::ElementId elementId, Types::EventCause cause) noexcept
    {
        if(state_ == nullptr || !state_->open)
        {
            return Status(StatusCode::NotOpen);
        }

        elementId = state_->resolveElementId(elementId);
        const auto [deviceIndex, elementIndex] = state_->findElementIndex(elementId);
        if(deviceIndex == state_->devices.size())
        {
            return Status(StatusCode::NotFound);
        }

        // Invalidate the retained state before removing its descriptor.
        Types::DeviceInfo &device = state_->devices[deviceIndex];
        Types::ElementInfo &element = device.elements[elementIndex];
        state_->elementSourceBindings.erase(
            std::remove_if(
                state_->elementSourceBindings.begin(),
                state_->elementSourceBindings.end(),
                [elementId](const SystemState::ElementSourceBinding &binding)
                {
                    return binding.element == elementId;
                }),
            state_->elementSourceBindings.end());
        const std::size_t stateIndex = state_->findStateIndex(element.id);
        if(stateIndex != state_->states.size())
        {
            Types::ElementState &elementState = state_->states[stateIndex];
            const bool previousKnown = elementState.validity == Types::ValueValidity::Valid;
            elementState.validity = Types::ValueValidity::Unavailable;
            state_->appendEvent({
                .kind = Types::EventKind::ElementInvalidated,
                .cause = cause,
                .data =
                    Types::ElementEvent{
                        .id = element.id,
                        .value = elementState.value,
                        .previousValue = elementState.value,
                        .previousKnown = previousKnown,
                    },
            });
        }

        state_->clearElementSuppressions(element.id);

        device.elements.erase(device.elements.begin() + static_cast<std::ptrdiff_t>(elementIndex));
        const std::uint64_t revision = ++state_->deviceRevision;
        device.descriptorRevision = revision;
        state_->appendEvent({
            .kind = Types::EventKind::DeviceChanged,
            .cause = cause,
            .data = Types::DeviceEvent{device.id, revision},
        });
        return {};
    }
} // namespace GameWIP::Input::Internal
