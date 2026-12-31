/// @file event_storage.h
/// @brief Shared fixed-capacity event-storage helpers.

#pragma once

#include <cstddef>
#include <span>
#include <utility>

namespace GameWIP::Desktop::Internal
{
    /// ------------------------------------------------------------
    /// Fixed-ring storage mechanics
    /// ------------------------------------------------------------

    template <typename State> [[nodiscard]] std::size_t eventStorageIndex(const State &state, std::size_t logicalIndex) noexcept
    {
        return (state.eventHead + logicalIndex) % state.eventStorage.size();
    }

    enum class EventTransfer
    {
        Copy,
        Move
    };

    template <EventTransfer Transfer, typename Event>
    void removeQueuedEvent(std::span<Event> storage, std::size_t head, std::size_t &count, std::size_t index) noexcept
    {
        for(std::size_t current = index; current + 1 < count; ++current)
        {
            Event &destination = storage[(head + current) % storage.size()];
            Event &source = storage[(head + current + 1) % storage.size()];
            if constexpr(Transfer == EventTransfer::Move)
            {
                destination = std::move(source);
            }
            else
            {
                destination = source;
            }
        }

        storage[(head + count - 1) % storage.size()] = {};
        --count;
    }

    template <EventTransfer Transfer, typename Event>
    void popQueuedEvent(std::span<Event> storage, std::size_t &head, std::size_t &count, Event &outEvent) noexcept
    {
        Event &slot = storage[head];
        if constexpr(Transfer == EventTransfer::Move)
        {
            outEvent = std::move(slot);
        }
        else
        {
            outEvent = slot;
        }
        slot = {};
        head = (head + 1) % storage.size();
        --count;
        if(count == 0)
        {
            head = 0;
        }
    }

    template <typename Event> void clearQueuedEventStorage(std::span<Event> storage, std::size_t &head, std::size_t &count) noexcept
    {
        if(!storage.empty())
        {
            for(std::size_t index = 0; index < count; ++index)
            {
                storage[(head + index) % storage.size()] = {};
            }
        }

        head = 0;
        count = 0;
    }

    /// @brief Clears queued ring slots and releases the retained storage view.
    template <typename Event> void clearRetainedEventStorage(std::span<Event> &storage, std::size_t &head, std::size_t &count) noexcept
    {
        clearQueuedEventStorage(storage, head, count);
        storage = {};
    }
} // namespace GameWIP::Desktop::Internal
