#pragma once

#include "ob/events.hpp"
#include "ob/order_book.hpp"
#include "ob/types.hpp"

#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>

namespace ob
{
    // The starting point of the optimizations: what a careful developer writes with the standard containers.
    // Complexities are already good (O(1) cancel and best price, O(log levels) insertion). The cost is elsewhere:
    // one heap allocation per node, and nodes scattered in memory. Kept as is, so every gain stays measurable.
    class BaselineBook
    {
    public:
        explicit BaselineBook(const BookConfig& config = {});

#pragma region Requests

        Events add(const NewOrder& request);                   // Submits an order. O(log levels) + O(trades).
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
        // Orders of one price.
        struct PriceLevel
        {
            std::list<Order> queue;      // Oldest order first.
            Volume           volume = 0; // Sum of the open quantities of the queue.
        };

        using Bids = std::map<Price, PriceLevel, std::greater<>>; // Best (highest) price first.
        using Asks = std::map<Price, PriceLevel, std::less<>>;    // Best (lowest) price first.

        // Where a resting order lives. Iterators of std::map and std::list stay valid until their element is erased.
        struct Location
        {
            std::list<Order>::iterator order; // Position in the queue.
            Bids::iterator             bid;   // Level of a buy order (unused by a sell order).
            Asks::iterator             ask;   // Level of a sell order (unused by a buy order).
        };
        using Index = std::unordered_map<OrderId, Location>;

        // True if the price is outside the range of the book.
        [[nodiscard]] bool isOutOfRange(Price price) const noexcept
        {
            return price < m_config.minPrice || price > m_config.maxPrice;
        }

        // Trades the order against the other side while prices allow it.
        void match(Order& taker, bool hasLimit);

        // Same, on the levels of the other side.
        template <typename Levels>
        void matchAgainst(Levels& levels, Order& taker, bool hasLimit);

        // Appends the order to the queue of its price and indexes it.
        void rest(const Order& order);

        // Takes an indexed order out of the book.
        void remove(Index::iterator entry);

        BookConfig  m_config; // Limits of the book.
        Bids        m_bids;   // Buy levels.
        Asks        m_asks;   // Sell levels.
        Index       m_index;  // Order id to location.
        EventBuffer m_events; // Answer to the current request.
    };
    static_assert(OrderBook<BaselineBook>);
}
