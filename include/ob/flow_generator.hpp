#pragma once

#include "ob/book_baseline.hpp"
#include "ob/flow.hpp"
#include "ob/random.hpp"
#include "ob/types.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace ob
{
    // Settings of a synthetic flow. The same settings always give the same messages.
    struct FlowConfig
    {
        std::uint64_t seed          = 1;         // Seed of the random generator.
        std::uint64_t messageCount  = 1'000'000; // Messages after the warm-up.
        std::uint32_t restingOrders = 10'000;    // Orders placed by the warm-up, then size around which the book stays.
        BookConfig    book{.minPrice = 1, .maxPrice = 20'000, .maxOrders = 65'536}; // Limits of the target book.
    };

    // Draws a plausible order flow, after the "zero-intelligence" models of the literature: every price is drawn
    // relative to the best price of the other side, and the market moves only through the orders themselves.
    // Mostly adds and cancels, with a few aggressive orders. The generator keeps its own book, so that cancels and
    // modifies always name an order that is really resting. Integer arithmetic only, to be identical everywhere.
    class FlowGenerator
    {
    public:
        // Throws std::invalid_argument if the book is too small for the requested flow.
        explicit FlowGenerator(const FlowConfig& config);

        // Header describing the whole flow.
        [[nodiscard]] FlowHeader header() const noexcept;

        // Draws the next message. The first header().warmupCount ones only fill the book.
        Message next();

    private:
#pragma region Message kinds

        [[nodiscard]] Message drawMessage();             // Any message, according to the mix.
        [[nodiscard]] Message passiveAdd();              // Limit order that cannot trade at once.
        [[nodiscard]] Message aggressiveLimit();         // Limit order that reaches the best price of the other side.
        [[nodiscard]] Message immediate(OrderType type); // Market or IOC order.
        [[nodiscard]] Message cancel();                  // Cancel of a resting order.
        [[nodiscard]] Message modify();                  // Lower quantity, or new price.

#pragma endregion

#pragma region Draws

        [[nodiscard]] Side    drawSide() noexcept;           // Buy or sell, evenly.
        [[nodiscard]] Qty     drawQty() noexcept;            // Round lot, 10 to 100.
        [[nodiscard]] Price   oppositeBest(Side side) const; // Best price an order of this side can trade at.
        [[nodiscard]] Price   drawPassivePrice(Side side); // Near the best price without reaching it, with a long tail.
        [[nodiscard]] Price   drawCrossingPrice(Side side); // Best price of the other side, or a few ticks beyond.
        [[nodiscard]] OrderId drawTarget() noexcept;        // Resting order, recent ones more often.

#pragma endregion

#pragma region Resting orders

        void track(OrderId id);              // Adds an id to the resting set.
        void untrack(OrderId id);            // Removes an id from the resting set, if present.
        void update(const Message& message); // Applies a message to the book and to the resting set.

#pragma endregion

        FlowConfig    m_config;       // Settings.
        Pcg32         m_random;       // Source of every draw.
        BaselineBook  m_book;         // State of the target book.
        OrderId       m_nextId   = 1; // Id of the next new order.
        std::uint64_t m_produced = 0; // Messages drawn so far.

        std::vector<OrderId>                     m_resting;   // Ids of the resting orders, in no useful order.
        std::unordered_map<OrderId, std::size_t> m_positions; // Id to index in m_resting.
    };
}
