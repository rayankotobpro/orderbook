#include "ob/id_index.hpp"
#include "ob/order_pool.hpp"
#include "ob/random.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace
{
    // Index with the pool it relies on, used like the book does.
    struct IndexedPool
    {
        explicit IndexedPool(std::size_t capacity)
            : pool(capacity)
            , index(capacity)
        {
        }

        ob::Slot add(ob::OrderId id)
        {
            const ob::Slot slot = pool.acquire();
            pool[slot].order.id = id;
            index.insert(id, slot);
            return slot;
        }

        void remove(ob::OrderId id, ob::Slot slot)
        {
            pool.release(slot);
            index.erase(id, slot);
        }

        ob::OrderPool pool;
        ob::IdIndex   index;
    };

    // Inverse of the multiplier of the hash, modulo 2^64: its small multiples all have the same 32 bits of hash.
    constexpr std::uint64_t inverseOfMultiplier()
    {
        constexpr std::uint64_t kMultiplier = 0x9E3779B97F4A7C15;
        std::uint64_t           inverse     = kMultiplier;
        for (int i = 0; i < 6; ++i)
            inverse *= 2 - kMultiplier * inverse; // Newton's method doubles the number of correct bits.
        return inverse;
    }
}

TEST_SUITE("id index")
{
    TEST_CASE("Ids are found until they are erased, extreme values included")
    {
        constexpr ob::OrderId kLargest = ~ob::OrderId{0};
        IndexedPool           orders(2);
        CHECK(orders.index.find(0, orders.pool) == ob::kNoSlot);
        const ob::Slot first  = orders.add(0);
        const ob::Slot second = orders.add(kLargest);
        CHECK(orders.index.find(0, orders.pool) == first);
        CHECK(orders.index.find(kLargest, orders.pool) == second);
        CHECK(orders.index.size() == 2);
        orders.remove(0, first);
        CHECK(orders.index.find(0, orders.pool) == ob::kNoSlot);
        CHECK(orders.index.find(kLargest, orders.pool) == second);
        CHECK(orders.index.size() == 1);
    }

    TEST_CASE("Same answers as std::unordered_map on random operations")
    {
        constexpr std::size_t kCapacity = 60;
        // Consecutive ids, ids with a pattern, and the worst case: ids that all have the same hash.
        for (const std::uint64_t spacing : {std::uint64_t{1}, std::uint64_t{1} << 40, inverseOfMultiplier()}) {
            CAPTURE(spacing);
            ob::Pcg32                                 random(5);
            IndexedPool                               orders(kCapacity);
            std::unordered_map<ob::OrderId, ob::Slot> expected;
            int                                       differences = 0;
            for (int i = 0; i < 100'000; ++i) {
                const ob::OrderId id = random.below(100) * spacing;
                if (const auto entry = expected.find(id); entry != expected.end()) {
                    orders.remove(id, entry->second);
                    expected.erase(entry);
                } else if (expected.size() < kCapacity) {
                    expected.emplace(id, orders.add(id));
                }
                const ob::OrderId other = random.below(100) * spacing;
                const auto        entry = expected.find(other);
                const ob::Slot    slot  = entry == expected.end() ? ob::kNoSlot : entry->second;
                differences += orders.index.find(other, orders.pool) != slot ? 1 : 0;
                differences += orders.index.size() != expected.size() ? 1 : 0;
            }
            CHECK(differences == 0);
        }
    }
}
