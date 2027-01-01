#pragma once

#include "ob/events.hpp"
#include "ob/order_book.hpp"
#include "ob/types.hpp"

#include <cstddef>
#include <list>
#include <map>
#include <optional>
#include <span>

namespace ob
{
    // The oracle: the simplest book that follows the rules, against which the others are checked.
    // Readability is its only goal. Finding an order scans the whole book, and nothing is cached.
    class ReferenceBook
    {
    public:
        explicit ReferenceBook(const BookConfig& config = {});

#pragma region Requests

        Events add(const NewOrder& request);                   // Submits an order.
        Events cancel(OrderId id);                             // Removes a resting order.
        Events modify(OrderId id, Price newPrice, Qty newQty); // Changes price and open quantity.

#pragma endregion

#pragma region Queries

        [[nodiscard]] std::optional<Level> bestBid() const;                                 // Highest buy level.
        [[nodiscard]] std::optional<Level> bestAsk() const;                                 // Lowest sell level.
        [[nodiscard]] std::size_t          depth(Side side, std::span<Level> levels) const; // Best levels of a side.
        [[nodiscard]] std::optional<Order> find(OrderId id) const;                          // Resting order by id.
        [[nodiscard]] std::size_t          orderCount() const;                              // Resting orders.

#pragma endregion

    private:
        using Queue  = std::list<Order>;       // Orders of one price, oldest first.
        using Levels = std::map<Price, Queue>; // Price levels, lowest price first on both sides.

        [[nodiscard]] Levels&       levels(Side side) { return side == Side::Buy ? m_bids : m_asks; }
        [[nodiscard]] const Levels& levels(Side side) const { return side == Side::Buy ? m_bids : m_asks; }

        // Oldest order at the best price of a side, or nullptr if the side is empty.
        [[nodiscard]] Order* bestOrder(Side side);

        // Trades the order against the other side while prices allow it.
        void match(Order& taker, OrderType type);

        // Appends the order to the queue of its price.
        void rest(const Order& order);

        // Takes an order out of the book. The order must be resting.
        void remove(const Order& order);

        BookConfig  m_config; // Limits of the book.
        Levels      m_bids;   // Buy orders.
        Levels      m_asks;   // Sell orders.
        EventBuffer m_events; // Answer to the current request.
    };
    static_assert(OrderBook<ReferenceBook>);
}
