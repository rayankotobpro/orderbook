#pragma once

#include "ob/events.hpp"
#include "ob/id_index.hpp"
#include "ob/order_book.hpp"
#include "ob/order_pool.hpp"
#include "ob/tick_set.hpp"
#include "ob/types.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace ob
{
    // The optimized book. Same rules and same answers as the others, but nothing is allocated once it is built:
    //   - orders live in a pool, and the queue of a price is a list that runs through them;
    //   - price levels are a flat array indexed by tick, so a price leads to its level without any search.
    // A price never holds buys and sells at the same time, since they would trade: one array serves both sides.
    class FastBook
    {
    public:
        explicit FastBook(const BookConfig& config = {}); // Throws std::invalid_argument on an unusable range.

#pragma region Requests

        Events add(const NewOrder& request);                   // Submits an order. O(1) + O(trades).
        Events cancel(OrderId id);                             // Removes a resting order. O(1).
        Events modify(OrderId id, Price newPrice, Qty newQty); // Changes price and open quantity.

#pragma endregion

#pragma region Queries

        [[nodiscard]] std::optional<Level> bestBid() const;                                 // Highest buy level. O(1).
        [[nodiscard]] std::optional<Level> bestAsk() const;                                 // Lowest sell level. O(1).
        [[nodiscard]] std::size_t          depth(Side side, std::span<Level> levels) const; // Best levels of a side.
        [[nodiscard]] std::optional<Order> find(OrderId id) const;                          // Resting order. O(1).
        [[nodiscard]] std::size_t          orderCount() const { return m_index.size(); }    // Resting orders. O(1).

#pragma endregion

    private:
        // True if the price is outside the range of the book.
        [[nodiscard]] bool isOutOfRange(Price price) const noexcept
        {
            return price < m_config.minPrice || price > m_config.maxPrice;
        }

        [[nodiscard]] Tick tickOf(Price price) const noexcept { return price - m_config.minPrice; }

        // Level of a tick.
        [[nodiscard]] PriceLevel& level(Tick tick) noexcept { return m_levels[static_cast<std::size_t>(tick)]; }

        // Public view of a tick, or nothing if it is one of the two "no level" values.
        [[nodiscard]] std::optional<Level> view(Tick tick) const;

        // Trades the order against the other side, as far as the limit.
        void match(Order& taker, Tick limit);

        // Trades the order against the queue of one level.
        void fill(Order& taker, PriceLevel& level);

        // Puts what is left of an order at the end of the queue of its price.
        void rest(const Order& order);

        // Takes a resting order out of its level.
        void detach(Slot slot);

        BookConfig              m_config;                                                // Limits of the book.
        Tick                    m_tickCount = m_config.maxPrice - m_config.minPrice + 1; // Number of prices.
        Tick                    m_bestBid   = -1;          // Highest tick with buys, or -1.
        Tick                    m_bestAsk   = m_tickCount; // Lowest tick with sells, or m_tickCount.
        std::vector<PriceLevel> m_levels;                  // One level per price.
        TickSet                 m_occupied;                // Ticks that have orders.
        OrderPool               m_orders;                  // Resting orders.
        IdIndex                 m_index;                   // Order id to slot.
        EventBuffer             m_events;                  // Answer to the current request.
    };
    static_assert(OrderBook<FastBook>);
}
