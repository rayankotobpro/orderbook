#pragma once

#include "ob/order_pool.hpp"
#include "ob/types.hpp"

#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ob
{
    // Hash table from order id to pool slot, allocated once: open addressing with linear probing, so that a search
    // reads consecutive memory instead of following pointers. At most a quarter full.
    //
    // An entry holds 32 bits of the hash instead of the id, which is already in the pool. The table is twice smaller,
    // and that matters: the larger it is, the more often an entry has left the cache when it is needed.
    class IdIndex
    {
    public:
        // Holds up to maxOrders ids.
        explicit IdIndex(std::size_t maxOrders)
            : m_entries(std::bit_ceil(maxOrders * 4))
            , m_mask(m_entries.size() - 1)
        {
        }

        // Slot of an id, or kNoSlot. The pool confirms the id, because two ids may share the same 32 bits of hash.
        [[nodiscard]] Slot find(OrderId id, const OrderPool& pool) const noexcept
        {
            const std::uint32_t hash     = hashOf(id);
            std::size_t         position = hash & m_mask;
            while (true) {
                const Entry entry = m_entries[position];
                if (entry.slot == kNoSlot || (entry.hash == hash && pool[entry.slot].order.id == id))
                    return entry.slot;
                position = (position + 1) & m_mask;
            }
        }

        // Adds an id that is not in the table.
        void insert(OrderId id, Slot slot) noexcept
        {
            assert(m_size + 1 < m_entries.size());
            const std::uint32_t hash     = hashOf(id);
            std::size_t         position = hash & m_mask;
            while (m_entries[position].slot != kNoSlot)
                position = (position + 1) & m_mask;
            m_entries[position] = {.hash = hash, .slot = slot};
            ++m_size;
        }

        // Removes an id that is in the table with this slot. The entries that follow move back to fill the hole:
        // unlike "deleted" marks, this keeps searches short for ever.
        void erase(OrderId id, Slot slot) noexcept
        {
            std::size_t hole = hashOf(id) & m_mask;
            while (m_entries[hole].slot != slot)
                hole = (hole + 1) & m_mask;

            for (std::size_t next = (hole + 1) & m_mask; m_entries[next].slot != kNoSlot; next = (next + 1) & m_mask) {
                // An entry can move back only if its first choice is not between the hole and itself.
                const std::size_t distanceFromHome = (next - m_entries[next].hash) & m_mask;
                const std::size_t distanceFromHole = (next - hole) & m_mask;
                if (distanceFromHome >= distanceFromHole) {
                    m_entries[hole] = m_entries[next];
                    hole            = next;
                }
            }
            m_entries[hole].slot = kNoSlot;
            --m_size;
        }

        // Number of ids in the table.
        [[nodiscard]] std::size_t size() const noexcept { return m_size; }

    private:
        struct Entry
        {
            std::uint32_t hash = 0;       // Hash of the id. Its low bits give the first position to try.
            Slot          slot = kNoSlot; // Value. kNoSlot marks a free entry.
        };

        // The multiplication spreads ids that follow a pattern (1, 2, 3...).
        [[nodiscard]] static std::uint32_t hashOf(OrderId id) noexcept
        {
            constexpr std::uint64_t kMultiplier = 0x9E3779B97F4A7C15; // 2^64 / golden ratio.
            return static_cast<std::uint32_t>(id * kMultiplier >> 32);
        }

        std::vector<Entry> m_entries;  // Table, a power of two long.
        std::size_t        m_mask;     // Size of the table - 1.
        std::size_t        m_size = 0; // Ids in the table.
    };
}
