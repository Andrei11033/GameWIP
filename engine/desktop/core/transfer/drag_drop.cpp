/// @file drag_drop.cpp
/// @brief Portable DragDrop validation, policy, lifecycle, and event queue.

#include "desktop/internal/results.h"
#include "desktop/transfer/drag_drop.h"

#include "desktop/internal/drag_drop_state.h"
#include "desktop/internal/window_state.h"
#include "desktop/platform/drag_drop.h"
#include "desktop/platform/window.h"
#include "unicode/unicode.h"

#include <exception>
#include <limits>
#include <new>
#include <thread>
#include <unordered_set>
#include <utility>

namespace GameWIP::Desktop::Internal
{
    /// ------------------------------------------------------------
    /// Effect policy and event queue
    /// ------------------------------------------------------------

    namespace
    {
        constexpr auto kAllEffects = Types::DragDrop::Effect::Copy | Types::DragDrop::Effect::Move | Types::DragDrop::Effect::Link;
        /// @brief Validates that no unsupported effect bits cross the internal policy boundary.
        [[nodiscard]] constexpr bool validEffectBits(Types::DragDrop::Effect value) noexcept
        {
            const std::uint32_t effectBits = static_cast<std::uint8_t>(value);
            const std::uint32_t allowedBits = static_cast<std::uint8_t>(kAllEffects);
            return (effectBits & ~allowedBits) == 0;
        }

        /// @brief Returns whether an event participates in the secondary movement index.
        [[nodiscard]] bool movement(const Types::DragDrop::Event &event) noexcept
        {
            return event.getIf<Types::DragDrop::Events::Moved>() != nullptr;
        }

        /// @brief Removes one movement event from the secondary linked list.
        void unlinkMovement(DragDropState &state, std::size_t slot) noexcept
        {
            const std::size_t previous = state.movementPrevious[slot];
            const std::size_t next = state.movementNext[slot];

            if(previous == DragDropState::noSlot)
            {
                state.movementHead = next;
            }
            else
            {
                state.movementNext[previous] = next;
            }

            if(next == DragDropState::noSlot)
            {
                state.movementTail = previous;
            }
            else
            {
                state.movementPrevious[next] = previous;
            }
            state.movementPrevious[slot] = DragDropState::noSlot;
            state.movementNext[slot] = DragDropState::noSlot;
        }

        /// @brief Removes a slot from both queue indexes and returns it to the free list.
        void removeSlot(DragDropState &state, std::size_t slot) noexcept
        {
            // Remove movement events from the secondary eviction index.
            if(movement(state.eventStorage[slot]))
            {
                unlinkMovement(state, slot);
            }

            const std::size_t previous = state.queuePrevious[slot];
            const std::size_t next = state.queueNext[slot];

            // Unlink the slot from FIFO order.
            if(previous == DragDropState::noSlot)
            {
                state.eventHead = next;
            }
            else
            {
                state.queueNext[previous] = next;
            }

            if(next == DragDropState::noSlot)
            {
                state.eventTail = previous;
            }
            else
            {
                state.queuePrevious[next] = previous;
            }

            // Clear its payload and return the slot to the free list.
            state.eventStorage[slot] = {};
            state.queuePrevious[slot] = DragDropState::noSlot;
            state.queueNext[slot] = DragDropState::noSlot;
            state.freeNext[slot] = state.freeHead;
            state.freeHead = slot;
            --state.eventCount;
        }

        /// @brief Appends a slot to FIFO order and indexes movement events for selective eviction.
        void appendSlot(DragDropState &state, std::size_t slot, Types::DragDrop::Event event) noexcept
        {
            // Link the slot at the FIFO tail.
            state.eventStorage[slot] = std::move(event);
            state.queuePrevious[slot] = state.eventTail;
            state.queueNext[slot] = DragDropState::noSlot;

            if(state.eventTail == DragDropState::noSlot)
            {
                state.eventHead = slot;
            }
            else
            {
                state.queueNext[state.eventTail] = slot;
            }
            state.eventTail = slot;

            // Track movement separately so terminal events can evict it first.
            if(movement(state.eventStorage[slot]))
            {
                state.movementPrevious[slot] = state.movementTail;
                state.movementNext[slot] = DragDropState::noSlot;

                if(state.movementTail == DragDropState::noSlot)
                {
                    state.movementHead = slot;
                }
                else
                {
                    state.movementNext[state.movementTail] = slot;
                }
                state.movementTail = slot;
            }

            // Count the slot only after both indexes are complete.
            ++state.eventCount;
        }
    } // namespace

    /// @brief Builds the queue and movement linked-list free-list for fixed-capacity storage.
    void initializeDragDropEventQueue(DragDropState &state)
    {
        const std::size_t capacity = state.eventStorage.size();

        // Initialize empty queue and movement indexes.
        state.queueNext.assign(capacity, DragDropState::noSlot);
        state.queuePrevious.assign(capacity, DragDropState::noSlot);
        state.movementNext.assign(capacity, DragDropState::noSlot);
        state.movementPrevious.assign(capacity, DragDropState::noSlot);
        state.freeNext.resize(capacity);

        // Link every slot into the free list.
        for(std::size_t slot = 0; slot < capacity; ++slot)
        {
            state.freeNext[slot] = slot + 1 < capacity ? slot + 1 : DragDropState::noSlot;
        }
        state.freeHead = capacity == 0 ? DragDropState::noSlot : 0;
    }

    /// @brief Allocates a nonzero session identity, skipping the wrapped zero value.
    Types::DragDrop::SessionId allocateDragDropSessionId(DragDropState &state) noexcept
    {
        std::uint64_t value = state.nextSessionId++;

        if(value == 0)
        {
            value = state.nextSessionId++;
        }

        return {value};
    }

    /// @brief Chooses one deterministic effect from the source/target intersection.
    Types::DragDrop::Effect negotiateDragDropEffect(
        Types::DragDrop::Effect source,
        Types::DragDrop::Effect target,
        Types::DragDrop::Effect preferred) noexcept
    {
        // Reject bits outside the portable effect set.
        if(!validEffectBits(source) || !validEffectBits(target) || !validEffectBits(preferred))
        {
            return Types::DragDrop::Effect::None;
        }

        // Keep only effects accepted by both sides.
        const auto candidates = source & target;

        if(candidates == Types::DragDrop::Effect::None)
        {
            return candidates;
        }
        const auto bits = static_cast<std::uint8_t>(candidates);

        if((bits & (bits - 1U)) == 0)
        {
            return candidates;
        }

        // Use a supported preference, then fall back to a stable order.
        if(preferred != Types::DragDrop::Effect::None && (candidates & preferred) == preferred &&
           (static_cast<std::uint8_t>(preferred) & (static_cast<std::uint8_t>(preferred) - 1U)) == 0)
        {
            return preferred;
        }

        for(const auto effect : {Types::DragDrop::Effect::Copy, Types::DragDrop::Effect::Move, Types::DragDrop::Effect::Link})
        {
            if((candidates & effect) != Types::DragDrop::Effect::None)
            {
                return effect;
            }
        }

        return Types::DragDrop::Effect::None;
    }

    /// @brief Queues movement updates compactly and reserves eviction for terminal events.
    bool enqueueDragDropEvent(DragDropState &state, Types::DragDrop::Events::Payload data, bool terminal) noexcept
    {
        // Reject events when no event storage was configured.
        if(state.eventStorage.empty())
        {
            return false;
        }
        Types::DragDrop::Event incoming{state.nextSequence++, std::move(data)};

        // Replace the latest movement event for the same drag session.
        if(const auto *moved = incoming.getIf<Types::DragDrop::Events::Moved>(); moved != nullptr && state.eventTail != DragDropState::noSlot)
        {
            if(auto *last = state.eventStorage[state.eventTail].getIf<Types::DragDrop::Events::Moved>();
               last != nullptr && last->sessionId == moved->sessionId)
            {
                const auto previous = last->previousRegion;
                state.eventStorage[state.eventTail] = std::move(incoming);

                if(auto *replacement = state.eventStorage[state.eventTail].getIf<Types::DragDrop::Events::Moved>())
                {
                    replacement->previousRegion = previous;
                }

                return true;
            }
        }

        // Drop non-terminal events when full; terminal events evict movement first.
        if(state.eventCount == state.eventStorage.size())
        {
            if(!terminal)
            {
                ++state.droppedEvents;
                return false;
            }
            removeSlot(state, state.movementHead != DragDropState::noSlot ? state.movementHead : state.eventHead);
            ++state.droppedEvents;
        }

        // Append the event through the intrusive free-slot and FIFO indexes.
        const std::size_t slot = state.freeHead;
        state.freeHead = state.freeNext[slot];
        state.freeNext[slot] = DragDropState::noSlot;
        appendSlot(state, slot, std::move(incoming));
        return true;
    }
} // namespace GameWIP::Desktop::Internal

namespace GameWIP::Desktop
{
    /// ------------------------------------------------------------
    /// Region validation and publication
    /// ------------------------------------------------------------

    namespace
    {
        using ErrorCode = GameWIP::Status::Types::Code;
        constexpr auto kAllEffects = Types::DragDrop::Effect::Copy | Types::DragDrop::Effect::Move | Types::DragDrop::Effect::Link;

        /// @brief Builds a portable status from a single error code.
        [[nodiscard]] GameWIP::Status::Types::Status error(ErrorCode code) noexcept
        {
            return GameWIP::Desktop::Internal::statusFor(code);
        }

        /// @brief Returns whether exactly one supported effect bit is selected.
        [[nodiscard]] bool singleEffect(Types::DragDrop::Effect effect) noexcept
        {
            const auto bits = static_cast<std::uint8_t>(effect);
            return bits != 0 && (bits & (bits - 1U)) == 0 && (effect & kAllEffects) == effect;
        }

        /// @brief Returns whether a region declares at least one supported effect.
        [[nodiscard]] bool validAllowed(Types::DragDrop::Effect effect) noexcept
        {
            return effect != Types::DragDrop::Effect::None && (effect & kAllEffects) == effect;
        }

        /// @brief Validates a non-empty logical region against native signed-coordinate limits.
        [[nodiscard]] bool validRect(const Types::LogicalRect &rect) noexcept
        {
            const auto right = static_cast<std::int64_t>(rect.position.x) + rect.size.width;
            const auto bottom = static_cast<std::int64_t>(rect.position.y) + rect.size.height;
            return rect.size.width != 0 && rect.size.height != 0 && right <= std::numeric_limits<std::int32_t>::max() &&
                   bottom <= std::numeric_limits<std::int32_t>::max();
        }

        /// @brief Validates a portable drag-and-drop format, including strict custom UTF-8.
        [[nodiscard]] bool validFormat(Types::DataTransfer::FormatView format) noexcept
        {
            using Kind = Types::DataTransfer::FormatKind;

            switch(format.kind())
            {
            case Kind::Text:
            case Kind::FileList:
            case Kind::Image:
                return format.customName().empty();
            case Kind::Custom:
                return !format.customName().empty() && !format.customName().contains('\0') &&
                       Unicode::Utf8::validate(format.customName()).outcome == Unicode::Types::ValidationOutcome::Valid;
            }

            return false;
        }

        /// @brief Validates, deduplicates, and owns a target's declarative region descriptions.
        [[nodiscard]] GameWIP::Status::Types::Status copyRegions(
            std::span<const Types::DragDrop::RegionDescription> source,
            std::vector<Internal::DragDropRegion> &destination) noexcept
        {
            if(source.empty())
            {
                return error(ErrorCode::InvalidArgument);
            }

            try
            {
                std::unordered_set<std::uint64_t> ids;
                destination.clear();
                destination.reserve(source.size());

                for(const auto &region : source)
                {
                    if(!region.id.isValid() || !ids.insert(region.id.value).second || (region.rect && !validRect(*region.rect)) ||
                       !validAllowed(region.effects.allowed) || !singleEffect(region.effects.preferred) ||
                       (region.effects.allowed & region.effects.preferred) != region.effects.preferred || region.formats.empty())
                    {
                        return error(ErrorCode::InvalidArgument);
                    }
                    Internal::DragDropRegion copy{region.id, region.rect, {}, {}, region.effects};
                    std::unordered_set<std::string> identities;
                    copy.formats.reserve(region.formats.size());

                    for(const auto format : region.formats)
                    {
                        if(!validFormat(format))
                        {
                            return error(ErrorCode::InvalidArgument);
                        }
                        std::string identity = std::to_string(static_cast<int>(format.kind()));

                        if(format.kind() == Types::DataTransfer::FormatKind::Custom)
                        {
                            identity += ':' + std::string(format.customName());
                        }

                        if(!identities.insert(identity).second)
                        {
                            return error(ErrorCode::InvalidArgument);
                        }
                        copy.formats.push_back({format.kind(), std::string(format.customName())});
                    }

                    destination.push_back(std::move(copy));
                }

                return GameWIP::Status::Types::Status{};
            }
            catch(const std::bad_alloc &)
            {
                return error(ErrorCode::OutOfMemory);
            }
            catch(...)
            {
                return error(ErrorCode::Unknown);
            }
        }

        /// @brief Returns the target state only when the current thread owns its lifetime.
        [[nodiscard]] Internal::DragDropState *owned(Internal::DragDropState *state) noexcept
        {
            return state && state->ownerThread == std::this_thread::get_id() ? state : nullptr;
        }
    } // namespace

    /// ------------------------------------------------------------
    /// Target lifecycle
    /// ------------------------------------------------------------

    DragDropTarget::DragDropTarget() noexcept = default;
    DragDropTarget::~DragDropTarget() noexcept
    {
        if(!state_)
        {
            return;
        }

        if(!Platform::dragDropTargetOwnedByCurrentThread(*state_))
        {
            if(Platform::deferDragDropCleanupToOwner(state_))
            {
                return;
            }

            if(!Platform::closeDragDropTargetBestEffort(*state_))
            {
                // Dispatcher shutdown removes native resources before unregistering
                // itself, so reaching this branch indicates a broken ownership invariant.
                std::terminate();
            }

            state_->clearRetainedEvents();
            return;
        }

        if(!Platform::closeDragDropTargetBestEffort(*state_))
        {
            if(!Platform::deferDragDropCleanupToOwner(state_))
            {
                // An owner dispatcher must accept cleanup until its destructor has
                // finalized every active target; failure here is an invariant violation.
                std::terminate();
            }

            return;
        }
        state_->clearRetainedEvents();
    }

    GameWIP::Status::Types::Result<void> DragDropTarget::open(Window &window, const Types::DragDrop::TargetDescription &description) noexcept
    {
        return open(window, description, Types::DragDrop::QueueConfiguration::owned());
    }

    GameWIP::Status::Types::Result<void> DragDropTarget::open(
        Window &window,
        const Types::DragDrop::TargetDescription &description,
        Types::DragDrop::QueueConfiguration queue) noexcept
    {
        // Validate the wrapper and requested queue storage.
        if(state_)
        {
            return error(ErrorCode::AlreadyOpen);
        }

        const auto *ownedQueue = std::get_if<Types::DragDrop::QueueConfiguration::Owned>(&queue.storage);
        const auto *borrowedQueue = std::get_if<Types::DragDrop::QueueConfiguration::Borrowed>(&queue.storage);

        if((ownedQueue != nullptr && ownedQueue->capacity == 0) || (borrowedQueue != nullptr && borrowedQueue->storage.empty()))
        {
            return error(ErrorCode::InvalidArgument);
        }

        // Require a live owner-thread Window without another drop mechanism.
        Internal::WindowState *windowState = Internal::WindowAccess::state(window);

        if(!windowState || !Platform::hasLiveNativeWindow(*windowState))
        {
            return error(ErrorCode::NotOpen);
        }

        if(!Platform::ownedByCurrentThread(*windowState))
        {
            return error(ErrorCode::ResourceBusy);
        }

        if(windowState->fileDropEnabled || Platform::hasDragDropTarget(*windowState))
        {
            return error(ErrorCode::ResourceBusy);
        }

        try
        {
            // Validate and prepare the complete region set before native registration.
            auto candidate = std::make_unique<Internal::DragDropState>();
            candidate->ownerThread = std::this_thread::get_id();
            candidate->windowId = windowState->id;
            candidate->window = windowState;
            GameWIP::Status::Types::Status result = copyRegions(description.regions, candidate->regions);

            if(!result.ok())
            {
                return result;
            }

            result = Platform::prepareDragDropRegions(candidate->regions);

            if(!result.ok())
            {
                return result;
            }

            if(ownedQueue != nullptr)
            {
                if(ownedQueue->capacity > candidate->internalEvents.max_size())
                {
                    return error(ErrorCode::InvalidArgument);
                }
                candidate->internalEvents.resize(ownedQueue->capacity);
                candidate->eventStorage = candidate->internalEvents;
            }
            else
            {
                candidate->eventStorage = borrowedQueue->storage;
            }

            // Build queue indexes, then register and publish the target.
            Internal::initializeDragDropEventQueue(*candidate);
            candidate->eventStorageKind = ownedQueue != nullptr ? Types::Events::StorageKind::Internal : Types::Events::StorageKind::External;
            result = Platform::openDragDropTarget(*candidate, *windowState);

            if(!result.ok())
            {
                static_cast<void>(Platform::closeDragDropTargetBestEffort(*candidate));
                return result;
            }
            state_ = std::move(candidate);
            return GameWIP::Status::Types::Status{};
        }
        catch(const std::bad_alloc &)
        {
            return error(ErrorCode::OutOfMemory);
        }
        catch(...)
        {
            return error(ErrorCode::Unknown);
        }
    }

    bool DragDropTarget::isOpen() const noexcept
    {
        return state_ && Platform::hasLiveDragDropTarget(*state_);
    }

    Types::LifetimeState DragDropTarget::lifetimeState() const noexcept
    {
        if(!state_)
        {
            return Types::LifetimeState::Closed;
        }

        if(state_->nativeDestroyedPendingFinalize)
        {
            return Types::LifetimeState::NativeDestroyedPendingFinalize;
        }

        return isOpen() ? Types::LifetimeState::Open : Types::LifetimeState::Closed;
    }

    GameWIP::Status::Types::Result<void> DragDropTarget::close() noexcept
    {
        if(!state_)
        {
            return GameWIP::Status::Types::Status{};
        }

        if(state_->nativeDestroyedPendingFinalize && !Platform::hasNativeDragDropResources(*state_))
        {
            state_->clearRetainedEvents();
            state_.reset();
            return GameWIP::Status::Types::Status{};
        }

        if(!owned(state_.get()))
        {
            return error(ErrorCode::ResourceBusy);
        }

        const auto result = Platform::closeDragDropTarget(*state_);
        if(result.hasValue() && result.value())
        {
            state_->clearRetainedEvents();
            state_.reset();
        }

        return Internal::result(result.status());
    }

    Types::WindowId DragDropTarget::windowId() const noexcept
    {
        return state_ ? state_->windowId : Types::WindowId{};
    }

    bool DragDropTarget::ownedByCurrentThread() const noexcept
    {
        return owned(state_.get()) != nullptr;
    }

    GameWIP::Status::Types::Result<void> DragDropTarget::setRegions(std::span<const Types::DragDrop::RegionDescription> regions) noexcept
    {
        if(!isOpen())
        {
            return error(ErrorCode::NotOpen);
        }

        if(!owned(state_.get()))
        {
            return error(ErrorCode::ResourceBusy);
        }

        std::vector<Internal::DragDropRegion> candidate;
        GameWIP::Status::Types::Status result = copyRegions(regions, candidate);
        if(result.ok())
        {
            result = Platform::prepareDragDropRegions(candidate);
        }

        if(result.ok())
        {
            state_->regions = std::move(candidate);
        }

        return result;
    }

    /// ------------------------------------------------------------
    /// Target event queue
    /// ------------------------------------------------------------

    bool DragDropTarget::popEvent(Types::DragDrop::Event &out) noexcept
    {
        if(!owned(state_.get()) || state_->eventCount == 0)
        {
            return false;
        }
        const std::size_t index = state_->eventHead;
        auto &slot = state_->eventStorage[index];
        out = std::move(slot);
        Internal::removeSlot(*state_, index);
        return true;
    }

    std::size_t DragDropTarget::popEvents(std::span<Types::DragDrop::Event> destination) noexcept
    {
        std::size_t count = 0;

        while(count < destination.size() && popEvent(destination[count]))
        {
            ++count;
        }

        return count;
    }

    void DragDropTarget::clearEvents() noexcept
    {
        if(!owned(state_.get()))
        {
            return;
        }

        while(state_->eventHead != Internal::DragDropState::noSlot)
        {
            Internal::removeSlot(*state_, state_->eventHead);
        }
    }

    Types::Events::QueueInfo DragDropTarget::eventQueueInfo() const noexcept
    {
        if(!state_)
        {
            return {};
        }
        return {state_->eventStorageKind, state_->eventStorage.size(), state_->eventCount, state_->droppedEvents};
    }

    void DragDropTarget::clearDroppedEventCount() noexcept
    {
        if(owned(state_.get()))
        {
            state_->droppedEvents = 0;
        }
    }
} // namespace GameWIP::Desktop

namespace GameWIP::Desktop::DragDrop
{
    /// ------------------------------------------------------------
    /// Source operation
    /// ------------------------------------------------------------

    Types::DragDrop::Result beginDrag(Window &source, const Types::DragDrop::Description &description) noexcept
    {
        auto *state = Internal::WindowAccess::state(source);

        if(!state || !Platform::hasLiveNativeWindow(*state))
        {
            return Types::DragDrop::Result::failure(GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::NotOpen));
        }

        if(!Platform::ownedByCurrentThread(*state))
        {
            return Types::DragDrop::Result::failure(GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::ResourceBusy));
        }
        return Platform::beginNativeDrag(*state, description);
    }
} // namespace GameWIP::Desktop::DragDrop
