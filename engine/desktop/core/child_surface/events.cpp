/// @file events.cpp
/// @brief Fixed-capacity ChildSurface event routing.

#include "desktop/internal/child_surface_state.h"
#include "desktop/internal/helpers/event_storage.h"

#include <utility>

namespace GameWIP::Desktop::Internal
{
    namespace
    {
        /// @brief Removes one queued event while preserving FIFO order.
        void removeAt(ChildSurfaceState &state, std::size_t index) noexcept
        {
            removeQueuedEvent<EventTransfer::Copy>(state.eventStorage, state.eventHead, state.eventCount, index);
        }

        /// @brief Removes one queued event while preserving FIFO order and accounting for loss.
        void discardAt(ChildSurfaceState &state, std::size_t index) noexcept
        {
            removeAt(state, index);
            ++state.droppedEvents;
        }

        /// @brief Extends a queued scale transition to the latest state.
        /// @return True when the aggregate transition returns to its starting scale and can be removed.
        bool mergeContentScaleChanged(
            Types::ChildSurface::Events::ContentScaleChanged &queued,
            const Types::ChildSurface::Events::ContentScaleChanged &latest) noexcept
        {
            const bool noNetScaleChange = queued.previousScale == latest.scale && queued.previousDpi == latest.dpi;
            queued.scale = latest.scale;
            queued.dpi = latest.dpi;
            queued.pixelSize = latest.pixelSize;
            return noNetScaleChange;
        }
    } // namespace

    /// @brief Returns whether a ChildSurface payload may be replaced by a newer payload of the same type.
    bool isChildSurfaceEventCoalescible(const Types::ChildSurface::Events::Payload &data) noexcept
    {
        using namespace Types::ChildSurface::Events;
        return std::holds_alternative<PositionChanged>(data) || std::holds_alternative<SizeChanged>(data) ||
               std::holds_alternative<PixelSizeChanged>(data) || std::holds_alternative<ContentScaleChanged>(data);
    }

    /// @brief Enqueues a ChildSurface event, coalescing geometry bursts before dropping durable events.
    ChildSurfaceEnqueueResult enqueueChildSurfaceEvent(ChildSurfaceState &state, Types::ChildSurface::Events::Payload data) noexcept
    {
        // Ignore native callbacks while the surface is being created.
        if(state.suppressEvents)
        {
            return ChildSurfaceEnqueueResult::Coalesced;
        }

        if(state.eventStorage.empty())
        {
            ++state.droppedEvents;
            return ChildSurfaceEnqueueResult::Dropped;
        }

        // Coalesce recent geometry updates before applying queue pressure.
        if(isChildSurfaceEventCoalescible(data))
        {
            for(std::size_t offset = state.eventCount; offset > 0; --offset)
            {
                auto &queued = state.eventStorage[eventStorageIndex(state, offset - 1)];

                if(!isChildSurfaceEventCoalescible(queued.data))
                {
                    break;
                }

                if(queued.data.index() == data.index())
                {
                    if(auto *queuedScale = std::get_if<Types::ChildSurface::Events::ContentScaleChanged>(&queued.data))
                    {
                        const auto &latestScale = std::get<Types::ChildSurface::Events::ContentScaleChanged>(data);

                        if(mergeContentScaleChanged(*queuedScale, latestScale))
                        {
                            removeAt(state, offset - 1);
                        }

                        return ChildSurfaceEnqueueResult::Coalesced;
                    }
                    queued.data = data;
                    return ChildSurfaceEnqueueResult::Coalesced;
                }
            }
        }

        // Preserve durable events by evicting a coalescible event when full.
        if(state.eventCount == state.eventStorage.size())
        {
            std::size_t replaceIndex = state.eventCount;

            for(std::size_t index = 0; index < state.eventCount; ++index)
            {
                if(isChildSurfaceEventCoalescible(state.eventStorage[eventStorageIndex(state, index)].data))
                {
                    replaceIndex = index;
                    break;
                }
            }

            if(replaceIndex == state.eventCount && std::holds_alternative<Types::ChildSurface::Events::NativeDestroyed>(data))
            {
                replaceIndex = 0;
            }

            if(replaceIndex == state.eventCount)
            {
                ++state.droppedEvents;
                return ChildSurfaceEnqueueResult::Dropped;
            }
            discardAt(state, replaceIndex);
        }

        // Append the event at the logical tail of the ring.
        const std::size_t slot = eventStorageIndex(state, state.eventCount);
        state.eventStorage[slot] = {state.nextSequence++, data};
        ++state.eventCount;
        return ChildSurfaceEnqueueResult::Queued;
    }
} // namespace GameWIP::Desktop::Internal
