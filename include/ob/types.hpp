#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ob
{
#pragma region Scalar types

    using Price   = std::int64_t;  // Price in ticks (smallest price step). Never a floating-point value.
    using Qty     = std::uint32_t; // Quantity of one order.
    using Volume  = std::uint64_t; // Sum of quantities over a price level.
    using OrderId = std::uint64_t; // Identifier chosen by the sender, unique among the resting orders.

#pragma endregion

#pragma region Enumerations

    // Side of the book an order belongs to.
    enum class Side : std::uint8_t
    {
        Buy,  // Bid: wants the lowest price.
        Sell, // Ask: wants the highest price.
    };

    // What happens to the quantity that cannot trade immediately.
    enum class OrderType : std::uint8_t
    {
        Limit,             // Rests in the book at its limit price.
        Market,            // Cancelled. Trades at any price: the price field is ignored.
        ImmediateOrCancel, // Cancelled. Trades at the limit price or better.
    };

#pragma endregion

#pragma region Structures

    // Order as submitted by a client.
    struct NewOrder
    {
        OrderId   id    = 0;                // Identifier used by later cancels and modifies.
        Side      side  = Side::Buy;        // Buy or sell.
        Price     price = 0;                // Limit price in ticks (ignored by market orders).
        Qty       qty   = 0;                // Quantity to trade.
        OrderType type  = OrderType::Limit; // Fate of the unfilled quantity.
    };

    // Order resting in the book.
    struct Order
    {
        OrderId id    = 0;         // Identifier given by the client.
        Price   price = 0;         // Limit price in ticks.
        Qty     qty   = 0;         // Quantity still open.
        Side    side  = Side::Buy; // Side it rests on.

        bool operator==(const Order&) const = default;
    };
    static_assert(sizeof(Order) == 24, "a resting order must stay compact: many are read per match");

    // Aggregated view of one price level (market data "L2").
    struct Level
    {
        Price         price  = 0; // Price of the level.
        Volume        volume = 0; // Total open quantity.
        std::uint32_t orders = 0; // Number of resting orders.

        bool operator==(const Level&) const = default;
    };

    // Limits fixed when a book is created. Every implementation enforces them the same way.
    struct BookConfig
    {
        Price       minPrice  = 1;       // Lowest accepted limit price.
        Price       maxPrice  = 100'000; // Highest accepted limit price.
        std::size_t maxOrders = 65'536;  // Maximum number of resting orders.
    };

#pragma endregion

#pragma region Helpers

    // Side an order of the given side trades against.
    [[nodiscard]] constexpr Side opposite(Side side) noexcept
    {
        return side == Side::Buy ? Side::Sell : Side::Buy;
    }

    // Human-readable name, for logs and test messages.
    [[nodiscard]] std::string_view sideName(Side side) noexcept;

#pragma endregion
}
