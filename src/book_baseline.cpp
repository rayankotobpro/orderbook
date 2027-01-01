#include "ob/book_baseline.hpp"

#include <algorithm>
#include <iterator>

namespace ob
{
    namespace
    {
        // Aggregated view of a map entry.
        template <typename Entry>
        Level toLevel(const Entry& entry)
        {
            const auto& [price, level] = entry;
            return {.price = price, .volume = level.volume, .orders = static_cast<std::uint32_t>(level.queue.size())};
        }

        // Copies the first levels of a side and returns how many.
        template <typename Levels>
        std::size_t copyLevels(const Levels& source, std::span<Level> target)
        {
            const std::size_t count = std::min(source.size(), target.size());
            auto              it    = source.begin();
            for (std::size_t i = 0; i < count; ++i, ++it)
                target[i] = toLevel(*it);
            return count;
        }
    }

    BaselineBook::BaselineBook(const BookConfig& config)
        : m_config(config)
        , m_events(config.maxOrders)
    {
        m_index.reserve(config.maxOrders);
    }

#pragma region Requests

    Events BaselineBook::add(const NewOrder& request)
    {
        m_events.clear();

        const bool hasLimit = request.type != OrderType::Market;
        const bool canRest  = request.type == OrderType::Limit;

        RejectReason reason = RejectReason::None;
        if (request.qty == 0)
            reason = RejectReason::ZeroQuantity;
        else if (hasLimit && isOutOfRange(request.price))
            reason = RejectReason::PriceOutOfRange;
        else if (m_index.contains(request.id))
            reason = RejectReason::DuplicateId;
        else if (canRest && m_index.size() >= m_config.maxOrders)
            reason = RejectReason::BookFull;

        if (reason != RejectReason::None) {
            m_events.reject(request.id, reason);
            return m_events.view();
        }

        Order order{.id = request.id, .price = hasLimit ? request.price : 0, .qty = request.qty, .side = request.side};
        m_events.ack(order);
        match(order, hasLimit);
        if (order.qty > 0) {
            if (canRest)
                rest(order);
            else
                m_events.cancel(order);
        }
        return m_events.view();
    }

    Events BaselineBook::cancel(OrderId id)
    {
        m_events.clear();

        const auto entry = m_index.find(id);
        if (entry == m_index.end()) {
            m_events.reject(id, RejectReason::UnknownId);
            return m_events.view();
        }
        m_events.cancel(*entry->second.order);
        remove(entry);
        return m_events.view();
    }

    Events BaselineBook::modify(OrderId id, Price newPrice, Qty newQty)
    {
        m_events.clear();

        const auto   entry  = m_index.find(id);
        RejectReason reason = RejectReason::None;
        if (newQty == 0)
            reason = RejectReason::ZeroQuantity;
        else if (isOutOfRange(newPrice))
            reason = RejectReason::PriceOutOfRange;
        else if (entry == m_index.end())
            reason = RejectReason::UnknownId;

        if (reason != RejectReason::None) {
            m_events.reject(id, reason);
            return m_events.view();
        }

        const Location& location = entry->second;
        Order&          resting  = *location.order;
        if (newPrice == resting.price && newQty <= resting.qty) {
            PriceLevel& level = resting.side == Side::Buy ? location.bid->second : location.ask->second;
            level.volume -= resting.qty - newQty;
            resting.qty = newQty;
            m_events.ack(resting);
            return m_events.view();
        }

        Order order{.id = id, .price = newPrice, .qty = newQty, .side = resting.side};
        m_events.ack(order);
        remove(entry);
        match(order, true);
        if (order.qty > 0)
            rest(order);
        return m_events.view();
    }

#pragma endregion

#pragma region Matching

    void BaselineBook::match(Order& taker, bool hasLimit)
    {
        if (taker.side == Side::Buy)
            matchAgainst(m_asks, taker, hasLimit);
        else
            matchAgainst(m_bids, taker, hasLimit);
    }

    template <typename Levels>
    void BaselineBook::matchAgainst(Levels& levels, Order& taker, bool hasLimit)
    {
        while (taker.qty > 0 && !levels.empty()) {
            const auto best          = levels.begin();
            auto& [bestPrice, level] = *best;

            // The map orders prices from best to worst for the taker: a limit that sorts before the best level
            // is a limit that this level does not satisfy. One test for both sides.
            if (hasLimit && levels.key_comp()(taker.price, bestPrice))
                return;

            while (taker.qty > 0 && !level.queue.empty()) {
                Order&    maker  = level.queue.front();
                const Qty traded = std::min(taker.qty, maker.qty);
                m_events.trade(taker, maker, traded);
                taker.qty -= traded;
                maker.qty -= traded;
                level.volume -= traded;
                if (maker.qty == 0) {
                    m_index.erase(maker.id);
                    level.queue.pop_front();
                }
            }
            if (level.queue.empty())
                levels.erase(best);
        }
    }

    void BaselineBook::rest(const Order& order)
    {
        const auto append = [&](auto& levels) {
            const auto  it    = levels.try_emplace(order.price).first;
            PriceLevel& level = it->second;
            level.queue.push_back(order);
            level.volume += order.qty;
            return it;
        };

        Location location;
        if (order.side == Side::Buy) {
            location.bid   = append(m_bids);
            location.order = std::prev(location.bid->second.queue.end());
        } else {
            location.ask   = append(m_asks);
            location.order = std::prev(location.ask->second.queue.end());
        }
        m_index.emplace(order.id, location);
    }

    void BaselineBook::remove(Index::iterator entry)
    {
        const Location location = entry->second;
        const auto     detach   = [&](auto& levels, auto it) {
            PriceLevel& level = it->second;
            level.volume -= location.order->qty;
            level.queue.erase(location.order);
            if (level.queue.empty())
                levels.erase(it);
        };

        if (location.order->side == Side::Buy)
            detach(m_bids, location.bid);
        else
            detach(m_asks, location.ask);
        m_index.erase(entry);
    }

#pragma endregion

#pragma region Queries

    std::optional<Level> BaselineBook::bestBid() const
    {
        return m_bids.empty() ? std::nullopt : std::optional(toLevel(*m_bids.begin()));
    }

    std::optional<Level> BaselineBook::bestAsk() const
    {
        return m_asks.empty() ? std::nullopt : std::optional(toLevel(*m_asks.begin()));
    }

    std::size_t BaselineBook::depth(Side side, std::span<Level> levels) const
    {
        return side == Side::Buy ? copyLevels(m_bids, levels) : copyLevels(m_asks, levels);
    }

    std::optional<Order> BaselineBook::find(OrderId id) const
    {
        const auto entry = m_index.find(id);
        return entry == m_index.end() ? std::nullopt : std::optional(*entry->second.order);
    }

#pragma endregion
}
