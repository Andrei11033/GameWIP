/// @file events.cpp
/// @brief Fixed-capacity Window event routing and calling-thread event pumping.

#include "desktop/internal/results.h"
#include "desktop/window/events.h"

#include "desktop/platform/window.h"
#include "desktop/internal/window_state.h"

#include <utility>

namespace GameWIP::Desktop::Internal
{
    namespace
    {
        /// @brief Maps a logical queue position to its fixed-storage ring slot.
        [[nodiscard]] std::size_t physicalIndex(const WindowState &state, std::size_t logicalIndex) noexcept
        {
            return (state.eventHead + logicalIndex) % state.eventStorage.size();
        }

        /// @brief Returns whether two payloads can share the latest coalesced event slot.
        [[nodiscard]] bool sameCoalescibleType(const Types::Events::Payload &left, const Types::Events::Payload &right) noexcept
        {
            return left.index() == right.index() && isCoalescible(left);
        }

        /// @brief Removes one queued event while preserving FIFO order.
        void removeAt(WindowState &state, std::size_t index) noexcept
        {
            for(std::size_t current = index; current + 1 < state.eventCount; ++current)
            {
                state.eventStorage[physicalIndex(state, current)] = std::move(state.eventStorage[physicalIndex(state, current + 1)]);
            }

            state.eventStorage[physicalIndex(state, state.eventCount - 1)] = {};
            --state.eventCount;
        }

        /// @brief Removes one queued event while preserving FIFO order and accounting for loss.
        void discardAt(WindowState &state, std::size_t index) noexcept
        {
            removeAt(state, index);
            ++state.droppedEvents;
        }

        /// @brief Extends a queued scale transition to the latest state.
        /// @return True when the aggregate transition returns to its starting scale and can be removed.
        bool mergeContentScaleChanged(Types::Events::ContentScaleChanged &queued, const Types::Events::ContentScaleChanged &latest) noexcept
        {
            const bool noNetScaleChange = queued.previousScale == latest.scale && queued.previousDpi == latest.dpi;
            queued.scale = latest.scale;
            queued.dpi = latest.dpi;
            queued.framebufferSize = latest.framebufferSize;
            return noNetScaleChange;
        }
    } // namespace

    /// @brief Returns whether a Window payload may be superseded by a later payload of the same type.
    bool isCoalescible(const Types::Events::Payload &data) noexcept
    {
        using namespace Types::Events;
        return std::holds_alternative<ClientPositionChanged>(data) || std::holds_alternative<ClientSizeChanged>(data) ||
               std::holds_alternative<FramebufferSizeChanged>(data) || std::holds_alternative<ContentScaleChanged>(data) ||
               std::holds_alternative<RedrawRequested>(data);
    }

    /// @brief Enqueues a Window event, preserving durable events when the fixed queue is full.
    EnqueueResult enqueueEvent(WindowState &state, Types::Events::Payload data) noexcept
    {
        // Ignore events during teardown and account for unavailable storage.
        if(state.suppressEvents)
        {
            return EnqueueResult::Coalesced;
        }

        if(state.eventStorage.empty())
        {
            ++state.droppedEvents;
            return EnqueueResult::Dropped;
        }

        // Merge recent replaceable events before enforcing queue capacity.
        if(isCoalescible(data))
        {
            for(std::size_t offset = state.eventCount; offset > 0; --offset)
            {
                Types::Event &queued = state.eventStorage[physicalIndex(state, offset - 1)];

                if(!isCoalescible(queued.data))
                {
                    break;
                }

                if(sameCoalescibleType(queued.data, data))
                {
                    if(auto *queuedScale = std::get_if<Types::Events::ContentScaleChanged>(&queued.data))
                    {
                        const auto &latestScale = std::get<Types::Events::ContentScaleChanged>(data);

                        if(mergeContentScaleChanged(*queuedScale, latestScale))
                        {
                            removeAt(state, offset - 1);
                        }

                        return EnqueueResult::Coalesced;
                    }
                    queued.data = std::move(data);
                    return EnqueueResult::Coalesced;
                }
            }
        }

        // Preserve durable events by evicting a coalescible event when the queue is full.
        if(state.eventCount == state.eventStorage.size())
        {
            std::size_t replaceIndex = state.eventCount;

            for(std::size_t index = 0; index < state.eventCount; ++index)
            {
                if(isCoalescible(state.eventStorage[physicalIndex(state, index)].data))
                {
                    replaceIndex = index;
                    break;
                }
            }

            if(replaceIndex == state.eventCount && std::holds_alternative<Types::Events::NativeDestroyed>(data))
            {
                replaceIndex = 0;
            }

            if(replaceIndex == state.eventCount)
            {
                ++state.droppedEvents;
                return EnqueueResult::Dropped;
            }
            discardAt(state, replaceIndex);
        }

        // Append the event at the logical tail of the ring.
        const std::size_t slot = physicalIndex(state, state.eventCount);
        state.eventStorage[slot] = Types::Event{state.nextSequence++, std::move(data)};
        ++state.eventCount;
        return EnqueueResult::Queued;
    }

    /// @brief Records one close request and avoids repeating it for the same open lifetime.
    EnqueueResult requestClose(WindowState &state, Types::Events::CloseRequestSource source) noexcept
    {
        if(state.closeRequested)
        {
            return EnqueueResult::Coalesced;
        }
        state.closeRequested = true;
        return enqueueEvent(state, Types::Events::CloseRequested{source});
    }

    /// @brief Publishes the interactive move/resize transition and its matching event.
    EnqueueResult setInteractiveMoveResizeActive(WindowState &state, bool active) noexcept
    {
        if(state.interactiveMoveResizeActive == active)
        {
            return EnqueueResult::Coalesced;
        }
        state.interactiveMoveResizeActive = active;

        if(state.presentationPublication != nullptr)
        {
            state.presentationPublication->publishInteractiveMoveResizeActive(active);
        }

        if(active)
        {
            return enqueueEvent(state, Types::Events::InteractiveMoveResizeStarted{});
        }

        return enqueueEvent(state, Types::Events::InteractiveMoveResizeEnded{});
    }
} // namespace GameWIP::Desktop::Internal

namespace GameWIP::Desktop::Events
{
    /// ------------------------------------------------------------
    /// Event pumping
    /// ------------------------------------------------------------

    Types::Events::PumpResult poll() noexcept
    {
        return Platform::pumpEvents(kNoWait, false);
    }

    Types::Events::PumpResult wait(std::chrono::milliseconds timeout) noexcept
    {
        if(timeout < kWaitForever)
        {
            return Types::Events::PumpResult::failure(GameWIP::Desktop::Internal::statusFor(GameWIP::Status::Types::Code::InvalidArgument));
        }
        return Platform::pumpEvents(timeout, true);
    }
} // namespace GameWIP::Desktop::Events
