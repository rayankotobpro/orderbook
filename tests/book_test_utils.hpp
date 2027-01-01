#pragma once

#include "ob/events.hpp"
#include "ob/types.hpp"

#include <doctest/doctest.h>

#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

// Short builders for requests and expected events, so that a scenario reads like a table.
namespace obtest
{
#pragma region Requests

    inline ob::NewOrder buy(ob::OrderId id, ob::Price price, ob::Qty qty)
    {
        return {.id = id, .side = ob::Side::Buy, .price = price, .qty = qty};
    }

    inline ob::NewOrder sell(ob::OrderId id, ob::Price price, ob::Qty qty)
    {
        return {.id = id, .side = ob::Side::Sell, .price = price, .qty = qty};
    }

    // Same order with another type.
    inline ob::NewOrder as(ob::OrderType type, ob::NewOrder order)
    {
        order.type = type;
        return order;
    }

#pragma endregion

#pragma region Expected events

    // Comparable and printable list of events.
    struct EventList
    {
        std::vector<ob::Event> events;

        EventList(std::initializer_list<ob::Event> list)
            : events(list)
        {
        }
        EventList(ob::Events view)
            : events(view.begin(), view.end())
        {
        }

        bool operator==(const EventList&) const = default;
    };

    inline ob::Event ack(const ob::NewOrder& order)
    {
        return {.id = order.id, .price = order.price, .qty = order.qty, .side = order.side};
    }

    inline ob::Event trade(ob::Side takerSide, ob::OrderId taker, ob::OrderId maker, ob::Price price, ob::Qty qty)
    {
        return {
            .id = taker, .makerId = maker, .price = price, .qty = qty, .type = ob::EventType::Trade, .side = takerSide};
    }

    inline ob::Event cancelled(const ob::NewOrder& order, ob::Qty qty)
    {
        return {.id = order.id, .price = order.price, .qty = qty, .type = ob::EventType::Cancel, .side = order.side};
    }

    inline ob::Event rejected(ob::OrderId id, ob::RejectReason reason)
    {
        return {.id = id, .type = ob::EventType::Reject, .reason = reason};
    }

    inline std::string describe(const ob::Event& event)
    {
        std::ostringstream out;
        out << ob::eventTypeName(event.type) << "(id " << event.id;
        if (event.type == ob::EventType::Reject)
            out << ", " << ob::rejectReasonName(event.reason);
        else
            out << ", " << ob::sideName(event.side) << ' ' << event.qty << " @ " << event.price;
        if (event.type == ob::EventType::Trade)
            out << ", maker " << event.makerId;
        out << ')';
        return out.str();
    }

    inline std::string describe(const EventList& list)
    {
        std::string text = "[";
        for (const ob::Event& event : list.events)
            text += (text.size() > 1 ? ", " : "") + describe(event);
        return text + "]";
    }

#pragma endregion
}

template <>
struct doctest::StringMaker<obtest::EventList>
{
    static String convert(const obtest::EventList& list) { return obtest::describe(list).c_str(); }
};

template <>
struct doctest::StringMaker<ob::Level>
{
    static String convert(const ob::Level& level)
    {
        std::ostringstream out;
        out << level.volume << " @ " << level.price << " (" << level.orders << " orders)";
        return out.str().c_str();
    }
};
