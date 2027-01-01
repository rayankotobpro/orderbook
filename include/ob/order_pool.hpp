#pragma once

#include "ob/types.hpp"

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace ob
{
    // Position of an order in the pool. Half the size of a pointer, and still valid if the pool moves.
    using Slot = std::uint32_t;

    inline constexpr Slot kNoSlot = std::numeric_limits<Slot>::max(); // "No order", like a null pointer.

    // Resting order with its links: the queue of a price is a list that runs through the orders themselves.
    struct alignas(32) OrderNode
    {
        Order order;              // The order.
        Slot  previous = kNoSlot; // Older neighbour in the queue.
        Slot  next     = kNoSlot; // Newer neighbour in the queue, or next free slot.
    };
    static_assert(sizeof(OrderNode) == 32, "an order never straddles two cache lines");

    // Fixed set of order slots, allocated once. The last slot released is the first one reused: it is probably still
    // in the cache.
    class OrderPool
    {
    public:
        // Throws std::invalid_argument if a Slot cannot number that many orders.
        explicit OrderPool(std::size_t capacity)
        {
            if (capacity >= kNoSlot)
                throw std::invalid_argument("too many orders for a book");
            m_nodes.resize(capacity);
            for (std::size_t i = capacity; i > 0; --i)
                release(static_cast<Slot>(i - 1));
        }

        // Takes a free slot. The caller checks that one is left.
        [[nodiscard]] Slot acquire() noexcept
        {
            assert(m_firstFree != kNoSlot);
            const Slot slot = m_firstFree;
            m_firstFree     = m_nodes[slot].next;
            return slot;
        }

        // Gives a slot back.
        void release(Slot slot) noexcept
        {
            m_nodes[slot].next = m_firstFree;
            m_firstFree        = slot;
        }

        // Order held by a slot.
        [[nodiscard]] OrderNode&       operator[](Slot slot) noexcept { return m_nodes[slot]; }
        [[nodiscard]] const OrderNode& operator[](Slot slot) const noexcept { return m_nodes[slot]; }

    private:
        std::vector<OrderNode> m_nodes;               // Storage, never resized.
        Slot                   m_firstFree = kNoSlot; // Head of the list of free slots.
    };

    // Orders waiting at one price, oldest first.
    struct PriceLevel
    {
        Volume        volume = 0;       // Sum of the open quantities.
        Slot          oldest = kNoSlot; // First order to trade.
        Slot          newest = kNoSlot; // Last order arrived.
        std::uint32_t orders = 0;       // Length of the queue.

        // Adds the order of a slot at the end of the queue.
        void append(OrderPool& pool, Slot slot) noexcept
        {
            OrderNode& node = pool[slot];
            node.previous   = newest;
            node.next       = kNoSlot;
            if (newest == kNoSlot)
                oldest = slot;
            else
                pool[newest].next = slot;
            newest = slot;
            volume += node.order.qty;
            ++orders;
        }

        // Takes the order of a slot out of the queue, wherever it is. O(1): its neighbours are in the node.
        void unlink(OrderPool& pool, Slot slot) noexcept
        {
            const OrderNode& node = pool[slot];
            if (node.previous == kNoSlot)
                oldest = node.next;
            else
                pool[node.previous].next = node.next;
            if (node.next == kNoSlot)
                newest = node.previous;
            else
                pool[node.next].previous = node.previous;
            volume -= node.order.qty;
            --orders;
        }
    };
}
