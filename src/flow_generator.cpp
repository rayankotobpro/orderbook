#include "ob/flow_generator.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace ob
{
    namespace
    {
        constexpr std::uint32_t kTailBits      = 9; // Passive orders rest at most 2^9 - 1 ticks from the best price.
        constexpr Price         kMinPriceRange = 2'000; // Room for the tail on both sides, and for the price to move.
        constexpr OrderId       kRecentIds     = 256;   // "Recent" means among this many last ids.
    }

    FlowGenerator::FlowGenerator(const FlowConfig& config)
        : m_config(config)
        , m_random(config.seed)
        , m_book(config.book)

    {
        if (config.restingOrders == 0 || config.book.maxOrders < std::size_t{config.restingOrders} * 2)
            throw std::invalid_argument("the book must hold at least twice the number of resting orders");
        if (config.book.maxPrice - config.book.minPrice < kMinPriceRange)
            throw std::invalid_argument("the price range of the book is too narrow");
        m_resting.reserve(config.book.maxOrders);
        m_positions.reserve(config.book.maxOrders);
    }

    FlowHeader FlowGenerator::header() const noexcept
    {
        return {.messageCount = m_config.restingOrders + m_config.messageCount,
                .warmupCount  = m_config.restingOrders,
                .seed         = m_config.seed,
                .minPrice     = m_config.book.minPrice,
                .maxPrice     = m_config.book.maxPrice,
                .maxOrders    = m_config.book.maxOrders};
    }

    Message FlowGenerator::next()
    {
        const bool    isWarmup = m_produced < m_config.restingOrders;
        const Message message  = isWarmup ? passiveAdd() : drawMessage();
        ++m_produced;
        update(message);
        return message;
    }

#pragma region Message kinds

    Message FlowGenerator::drawMessage()
    {
        // Out of 1000 messages. Adds and cancels swap roles when the book drifts too far from its target size.
        const std::uint32_t draw    = m_random.below(1000);
        const std::size_t   target  = m_config.restingOrders;
        const bool          isSmall = m_resting.size() < target - target / 10;
        const bool          isLarge = m_resting.size() > target + target / 10;
        if (draw < 930) {
            const bool wantsAdd = draw < 480;
            return m_resting.empty() || isSmall || (wantsAdd && !isLarge) ? passiveAdd() : cancel();
        }
        if (draw < 975 && !m_resting.empty())
            return modify();
        if (draw < 985)
            return aggressiveLimit();
        return immediate(draw < 995 ? OrderType::Market : OrderType::ImmediateOrCancel);
    }

    Message FlowGenerator::passiveAdd()
    {
        const Side side = drawSide();
        return {.id = m_nextId++, .price = drawPassivePrice(side), .qty = drawQty(), .side = side};
    }

    Message FlowGenerator::aggressiveLimit()
    {
        const Side side = drawSide();
        return {.id = m_nextId++, .price = drawCrossingPrice(side), .qty = drawQty(), .side = side};
    }

    Message FlowGenerator::immediate(OrderType type)
    {
        // One draw per statement: C++ does not specify the order of two draws in the same expression.
        const Side  side  = drawSide();
        const Price limit = drawCrossingPrice(side);
        const Qty   lot   = drawQty();
        const Qty   lots  = 1 + m_random.below(2);
        return {.id        = m_nextId++,
                .price     = type == OrderType::Market ? 0 : limit,
                .qty       = lot * lots,
                .side      = side,
                .orderType = type};
    }

    Message FlowGenerator::cancel()
    {
        return {.id = drawTarget(), .type = MessageType::Cancel};
    }

    Message FlowGenerator::modify()
    {
        const std::optional<Order> target = m_book.find(drawTarget());
        if (!target.has_value())
            throw std::logic_error("a tracked order is not in the book");

        const Order& order = *target;
        if (order.qty > 1 && m_random.below(2) == 0) {
            const Qty lower = 1 + m_random.below(order.qty - 1);
            return {.id = order.id, .price = order.price, .qty = lower, .type = MessageType::Modify};
        }
        return {.id = order.id, .price = drawPassivePrice(order.side), .qty = order.qty, .type = MessageType::Modify};
    }

#pragma endregion

#pragma region Draws

    Side FlowGenerator::drawSide() noexcept
    {
        return m_random.below(2) == 0 ? Side::Buy : Side::Sell;
    }

    Qty FlowGenerator::drawQty() noexcept
    {
        return 10 * (1 + m_random.below(10));
    }

    Price FlowGenerator::oppositeBest(Side side) const
    {
        const std::optional<Level> best = side == Side::Buy ? m_book.bestAsk() : m_book.bestBid();
        return best.has_value() ? best->price : (m_config.book.minPrice + m_config.book.maxPrice) / 2;
    }

    Price FlowGenerator::drawPassivePrice(Side side)
    {
        // A random scale, then a uniform distance at that scale: half of the orders end up within 15 ticks or so,
        // and a few of them hundreds of ticks away.
        const std::uint32_t bits     = 1 + m_random.below(kTailBits);
        const Price         distance = 1 + m_random.below((1u << bits) - 1);
        const Price         price = side == Side::Buy ? oppositeBest(side) - distance : oppositeBest(side) + distance;
        return std::clamp(price, m_config.book.minPrice, m_config.book.maxPrice);
    }

    Price FlowGenerator::drawCrossingPrice(Side side)
    {
        const Price depth = m_random.below(5);
        const Price price = side == Side::Buy ? oppositeBest(side) + depth : oppositeBest(side) - depth;
        return std::clamp(price, m_config.book.minPrice, m_config.book.maxPrice);
    }

    OrderId FlowGenerator::drawTarget() noexcept
    {
        // Half of the time, try a recent order: in real markets, most orders are cancelled soon after they arrive.
        if (m_random.below(2) == 0) {
            const OrderId age = 1 + m_random.below(static_cast<std::uint32_t>(kRecentIds));
            if (age < m_nextId && m_positions.contains(m_nextId - age))
                return m_nextId - age;
        }
        return m_resting[m_random.below(static_cast<std::uint32_t>(m_resting.size()))];
    }

#pragma endregion

#pragma region Resting orders

    void FlowGenerator::track(OrderId id)
    {
        if (m_positions.try_emplace(id, m_resting.size()).second)
            m_resting.push_back(id);
    }

    void FlowGenerator::untrack(OrderId id)
    {
        const auto entry = m_positions.find(id);
        if (entry == m_positions.end())
            return;

        // Fill the hole with the last id: O(1), and the order of the vector does not matter.
        const std::size_t position       = entry->second;
        m_resting[position]              = m_resting.back();
        m_positions[m_resting[position]] = position;
        m_resting.pop_back();
        m_positions.erase(id);
    }

    void FlowGenerator::update(const Message& message)
    {
        for (const Event& event : apply(m_book, message))
            if (event.type == EventType::Trade && !m_book.find(event.makerId).has_value())
                untrack(event.makerId);

        if (m_book.find(message.id).has_value())
            track(message.id);
        else
            untrack(message.id);
    }

#pragma endregion
}
