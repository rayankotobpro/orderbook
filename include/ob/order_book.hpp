#pragma once

#include "ob/events.hpp"
#include "ob/types.hpp"

#include <concepts>
#include <cstddef>
#include <optional>
#include <span>

namespace ob
{
    // Interface shared by every book implementation, checked at compile time (no virtual call).
    //
    // Common rules:
    //   - Matching is price-time: best price first, then the oldest order. Trades happen at the resting order's price.
    //   - Checks run in this order: quantity, price range, id, capacity. The first failure is the reject reason.
    //   - A full book refuses every new limit order, even one that would trade at once.
    //   - modify() sets the new open quantity. Same price and no increase: the order keeps its place in the queue.
    //     Otherwise it leaves the book and comes back as a new limit order, which may trade immediately.
    template <typename T>
    concept OrderBook = std::constructible_from<T, const BookConfig&> &&
                        requires(T book, const T view, const NewOrder& order, OrderId id, Price price, Qty qty,
                                 Side side, std::span<Level> levels) {
                            // Submits an order: Ack, trades, then Cancel if a market / IOC order is not filled.
                            { book.add(order) } -> std::same_as<Events>;
                            // Removes a resting order.
                            { book.cancel(id) } -> std::same_as<Events>;
                            // Changes the price and the open quantity of a resting order.
                            { book.modify(id, price, qty) } -> std::same_as<Events>;
                            // Best level of each side, or nothing if the side is empty.
                            { view.bestBid() } -> std::same_as<std::optional<Level>>;
                            { view.bestAsk() } -> std::same_as<std::optional<Level>>;
                            // Copies the best levels of a side into levels, best first, and returns how many.
                            { view.depth(side, levels) } -> std::same_as<std::size_t>;
                            // Resting order with this id, or nothing.
                            { view.find(id) } -> std::same_as<std::optional<Order>>;
                            // Number of resting orders.
                            { view.orderCount() } -> std::same_as<std::size_t>;
                        };
}
