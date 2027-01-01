#include "ob/book_reference.hpp"

#include <algorithm>

namespace ob
{
    ReferenceBook::ReferenceBook(const BookConfig& config)
        : m_config(config)
        , m_events(config.maxOrders)
    {
    }

#pragma region Requests

    Events ReferenceBook::add(const NewOrder& request)
    {
        m_events.clear();

        const bool isMarket   = request.type == OrderType::Market;
        const bool isLimit    = request.type == OrderType::Limit;
        const bool isPriceBad = request.price < m_config.minPrice || request.price > m_config.maxPrice;

        if (request.qty == 0)
            m_events.reject(request.id, RejectReason::ZeroQuantity);
        else if (!isMarket && isPriceBad)
            m_events.reject(request.id, RejectReason::PriceOutOfRange);
        else if (find(request.id).has_value())
            m_events.reject(request.id, RejectReason::DuplicateId);
        else if (isLimit && orderCount() >= m_config.maxOrders)
            m_events.reject(request.id, RejectReason::BookFull);
        else {
            Order order{
                .id = request.id, .price = isMarket ? 0 : request.price, .qty = request.qty, .side = request.side};
            m_events.ack(order);
            match(order, request.type);

            if (order.qty > 0 && isLimit)
                rest(order);
            else if (order.qty > 0)
                m_events.cancel(order);
        }
        return m_events.view();
    }

    Events ReferenceBook::cancel(OrderId id)
    {
        m_events.clear();

        const std::optional<Order> order = find(id);
        if (order.has_value()) {
            remove(*order);
            m_events.cancel(*order);
        } else {
            m_events.reject(id, RejectReason::UnknownId);
        }
        return m_events.view();
    }

    Events ReferenceBook::modify(OrderId id, Price newPrice, Qty newQty)
    {
        m_events.clear();

        const std::optional<Order> current = find(id);
        if (newQty == 0)
            m_events.reject(id, RejectReason::ZeroQuantity);
        else if (newPrice < m_config.minPrice || newPrice > m_config.maxPrice)
            m_events.reject(id, RejectReason::PriceOutOfRange);
        else if (!current.has_value())
            m_events.reject(id, RejectReason::UnknownId);
        else {
            Order order{.id = id, .price = newPrice, .qty = newQty, .side = current->side};
            m_events.ack(order);

            if (newPrice == current->price && newQty <= current->qty) {
                Queue& queue                                  = levels(order.side).at(order.price);
                std::ranges::find(queue, id, &Order::id)->qty = newQty;
            } else {
                remove(*current);
                match(order, OrderType::Limit);
                if (order.qty > 0)
                    rest(order);
            }
        }
        return m_events.view();
    }

#pragma endregion

#pragma region Matching

    Order* ReferenceBook::bestOrder(Side side)
    {
        Levels& all = levels(side);
        if (all.empty())
            return nullptr;
        Queue& queue = side == Side::Buy ? all.rbegin()->second : all.begin()->second;
        return &queue.front();
    }

    void ReferenceBook::match(Order& taker, OrderType type)
    {
        while (taker.qty > 0) {
            Order* maker = bestOrder(opposite(taker.side));
            if (maker == nullptr)
                return;

            const bool isPriceGood =
                taker.side == Side::Buy ? maker->price <= taker.price : maker->price >= taker.price;
            if (type != OrderType::Market && !isPriceGood)
                return;

            const Qty traded = std::min(taker.qty, maker->qty);
            m_events.trade(taker, *maker, traded);
            taker.qty -= traded;
            maker->qty -= traded;
            if (maker->qty == 0)
                remove(Order{*maker}); // A copy: remove() destroys the order it is given.
        }
    }

    void ReferenceBook::rest(const Order& order)
    {
        levels(order.side)[order.price].push_back(order);
    }

    void ReferenceBook::remove(const Order& order)
    {
        Levels& all   = levels(order.side);
        Queue&  queue = all.at(order.price);
        queue.remove_if([&](const Order& candidate) { return candidate.id == order.id; });
        if (queue.empty())
            all.erase(order.price);
    }

#pragma endregion

#pragma region Queries

    std::optional<Level> ReferenceBook::bestBid() const
    {
        Level level;
        return depth(Side::Buy, {&level, 1}) == 1 ? std::optional(level) : std::nullopt;
    }

    std::optional<Level> ReferenceBook::bestAsk() const
    {
        Level level;
        return depth(Side::Sell, {&level, 1}) == 1 ? std::optional(level) : std::nullopt;
    }

    std::size_t ReferenceBook::depth(Side side, std::span<Level> levels) const
    {
        std::size_t count = 0;
        const auto  copy  = [&](const Levels::value_type& entry) {
            Level level{.price = entry.first};
            for (const Order& order : entry.second) {
                level.volume += order.qty;
                ++level.orders;
            }
            levels[count++] = level;
        };

        const Levels& all = this->levels(side);
        if (side == Side::Buy)
            for (auto it = all.rbegin(); it != all.rend() && count < levels.size(); ++it)
                copy(*it);
        else
            for (auto it = all.begin(); it != all.end() && count < levels.size(); ++it)
                copy(*it);
        return count;
    }

    std::optional<Order> ReferenceBook::find(OrderId id) const
    {
        for (const Levels* side : {&m_bids, &m_asks})
            for (const auto& [price, queue] : *side)
                for (const Order& order : queue)
                    if (order.id == id)
                        return order;
        return std::nullopt;
    }

    std::size_t ReferenceBook::orderCount() const
    {
        std::size_t count = 0;
        for (const Levels* side : {&m_bids, &m_asks})
            for (const auto& [price, queue] : *side)
                count += queue.size();
        return count;
    }

#pragma endregion
}
