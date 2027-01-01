#include "ob/book_fast.hpp"

#include <algorithm>

namespace ob
{
    FastBook::FastBook(const BookConfig& config)
        : m_config(config)
        , m_occupied(m_tickCount)
        , m_orders(config.maxOrders)
        , m_index(config.maxOrders)
        , m_events(config.maxOrders)
    {
        m_levels.resize(static_cast<std::size_t>(m_tickCount));
    }

#pragma region Requests

    Events FastBook::add(const NewOrder& request)
    {
        m_events.clear();

        const bool hasLimit = request.type != OrderType::Market;
        const bool canRest  = request.type == OrderType::Limit;

        RejectReason reason = RejectReason::None;
        if (request.qty == 0)
            reason = RejectReason::ZeroQuantity;
        else if (hasLimit && isOutOfRange(request.price))
            reason = RejectReason::PriceOutOfRange;
        else if (m_index.find(request.id, m_orders) != kNoSlot)
            reason = RejectReason::DuplicateId;
        else if (canRest && m_index.size() >= m_config.maxOrders)
            reason = RejectReason::BookFull;

        if (reason != RejectReason::None) {
            m_events.reject(request.id, reason);
            return m_events.view();
        }

        Order order{.id = request.id, .price = hasLimit ? request.price : 0, .qty = request.qty, .side = request.side};
        m_events.ack(order);

        // Without a limit, the order may go as far as the last price.
        const Tick lastTick = request.side == Side::Buy ? m_tickCount - 1 : 0;
        match(order, hasLimit ? tickOf(request.price) : lastTick);
        if (order.qty > 0) {
            if (canRest)
                rest(order);
            else
                m_events.cancel(order);
        }
        return m_events.view();
    }

    Events FastBook::cancel(OrderId id)
    {
        m_events.clear();

        const Slot slot = m_index.find(id, m_orders);
        if (slot == kNoSlot) {
            m_events.reject(id, RejectReason::UnknownId);
            return m_events.view();
        }
        m_events.cancel(m_orders[slot].order);
        detach(slot);
        m_index.erase(id, slot);
        return m_events.view();
    }

    Events FastBook::modify(OrderId id, Price newPrice, Qty newQty)
    {
        m_events.clear();

        const Slot   slot   = m_index.find(id, m_orders);
        RejectReason reason = RejectReason::None;
        if (newQty == 0)
            reason = RejectReason::ZeroQuantity;
        else if (isOutOfRange(newPrice))
            reason = RejectReason::PriceOutOfRange;
        else if (slot == kNoSlot)
            reason = RejectReason::UnknownId;

        if (reason != RejectReason::None) {
            m_events.reject(id, reason);
            return m_events.view();
        }

        Order& resting = m_orders[slot].order;
        if (newPrice == resting.price && newQty <= resting.qty) {
            level(tickOf(newPrice)).volume -= resting.qty - newQty;
            resting.qty = newQty;
            m_events.ack(resting);
            return m_events.view();
        }

        Order order{.id = id, .price = newPrice, .qty = newQty, .side = resting.side};
        m_events.ack(order);
        detach(slot);
        m_index.erase(id, slot);
        match(order, tickOf(newPrice));
        if (order.qty > 0)
            rest(order);
        return m_events.view();
    }

#pragma endregion

#pragma region Matching

    void FastBook::match(Order& taker, Tick limit)
    {
        // The "no level" values are beyond every limit, so an empty side needs no test of its own.
        if (taker.side == Side::Buy) {
            while (taker.qty > 0 && m_bestAsk <= limit) {
                PriceLevel& best = level(m_bestAsk);
                fill(taker, best);
                if (best.orders == 0) {
                    m_occupied.erase(m_bestAsk);
                    m_bestAsk = m_occupied.after(m_bestAsk);
                }
            }
        } else {
            while (taker.qty > 0 && m_bestBid >= limit) {
                PriceLevel& best = level(m_bestBid);
                fill(taker, best);
                if (best.orders == 0) {
                    m_occupied.erase(m_bestBid);
                    m_bestBid = m_occupied.before(m_bestBid);
                }
            }
        }
    }

    void FastBook::fill(Order& taker, PriceLevel& level)
    {
        while (taker.qty > 0 && level.orders > 0) {
            const Slot slot   = level.oldest;
            Order&     maker  = m_orders[slot].order;
            const Qty  traded = std::min(taker.qty, maker.qty);
            m_events.trade(taker, maker, traded);
            taker.qty -= traded;
            maker.qty -= traded;
            level.volume -= traded;
            if (maker.qty == 0) {
                m_index.erase(maker.id, slot);
                level.unlink(m_orders, slot);
                m_orders.release(slot);
            }
        }
    }

    void FastBook::rest(const Order& order)
    {
        const Slot slot      = m_orders.acquire();
        m_orders[slot].order = order;

        const Tick  tick   = tickOf(order.price);
        PriceLevel& target = level(tick);
        if (target.orders == 0)
            m_occupied.insert(tick);
        target.append(m_orders, slot);
        if (order.side == Side::Buy)
            m_bestBid = std::max(m_bestBid, tick);
        else
            m_bestAsk = std::min(m_bestAsk, tick);
        m_index.insert(order.id, slot);
    }

    void FastBook::detach(Slot slot)
    {
        const Tick  tick   = tickOf(m_orders[slot].order.price);
        PriceLevel& source = level(tick);
        source.unlink(m_orders, slot);
        m_orders.release(slot);
        if (source.orders == 0) {
            m_occupied.erase(tick);
            if (tick == m_bestBid)
                m_bestBid = m_occupied.before(tick);
            else if (tick == m_bestAsk)
                m_bestAsk = m_occupied.after(tick);
        }
    }

#pragma endregion

#pragma region Queries

    std::optional<Level> FastBook::view(Tick tick) const
    {
        if (tick < 0 || tick >= m_tickCount)
            return std::nullopt;
        const PriceLevel& source = m_levels[static_cast<std::size_t>(tick)];
        return Level{.price = m_config.minPrice + tick, .volume = source.volume, .orders = source.orders};
    }

    std::optional<Level> FastBook::bestBid() const
    {
        return view(m_bestBid);
    }

    std::optional<Level> FastBook::bestAsk() const
    {
        return view(m_bestAsk);
    }

    std::size_t FastBook::depth(Side side, std::span<Level> levels) const
    {
        const bool  isBuy = side == Side::Buy;
        Tick        tick  = isBuy ? m_bestBid : m_bestAsk;
        std::size_t count = 0;
        while (count < levels.size()) {
            const std::optional<Level> next = view(tick);
            if (!next.has_value())
                break;
            levels[count++] = *next;
            tick            = isBuy ? m_occupied.before(tick) : m_occupied.after(tick);
        }
        return count;
    }

    std::optional<Order> FastBook::find(OrderId id) const
    {
        const Slot slot = m_index.find(id, m_orders);
        return slot == kNoSlot ? std::nullopt : std::optional(m_orders[slot].order);
    }

#pragma endregion
}
