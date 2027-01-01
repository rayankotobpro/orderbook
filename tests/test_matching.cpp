#include "book_test_utils.hpp"
#include "ob/book_baseline.hpp"
#include "ob/book_fast.hpp"
#include "ob/book_reference.hpp"

#include <doctest/doctest.h>

#include <array>
#include <type_traits>
#include <vector>

using namespace obtest;
using ob::Level;
using ob::OrderType;
using ob::RejectReason;
using ob::Side;

// Every scenario runs on every implementation: they share one interface and one set of rules.
#define OB_BOOKS ob::ReferenceBook, ob::BaselineBook, ob::FastBook
TYPE_TO_STRING_AS("reference", ob::ReferenceBook);
TYPE_TO_STRING_AS("baseline", ob::BaselineBook);

namespace
{
    // Levels of one side, best first.
    template <typename Book>
    std::vector<Level> depthOf(const Book& book, Side side)
    {
        std::vector<Level> levels(16);
        levels.resize(book.depth(side, levels));
        return levels;
    }
}

TEST_SUITE("empty book")
{
    TEST_CASE_TEMPLATE("An empty book has no best price, no depth and no order", Book, OB_BOOKS)
    {
        const Book book;
        CHECK_FALSE(book.bestBid().has_value());
        CHECK_FALSE(book.bestAsk().has_value());
        CHECK(depthOf(book, Side::Buy).empty());
        CHECK(depthOf(book, Side::Sell).empty());
        CHECK(book.orderCount() == 0);
        CHECK_FALSE(book.find(1).has_value());
    }

    TEST_CASE_TEMPLATE("A market order on an empty book is cancelled in full", Book, OB_BOOKS)
    {
        Book       book;
        const auto order = as(OrderType::Market, buy(1, 0, 10));
        CHECK(EventList(book.add(order)) == EventList{ack(order), cancelled(order, 10)});
        CHECK(book.orderCount() == 0);
    }

    TEST_CASE_TEMPLATE("An IOC order on an empty book is cancelled in full", Book, OB_BOOKS)
    {
        Book       book;
        const auto order = as(OrderType::ImmediateOrCancel, sell(1, 100, 10));
        CHECK(EventList(book.add(order)) == EventList{ack(order), cancelled(order, 10)});
        CHECK(book.orderCount() == 0);
    }
}

TEST_SUITE("limit orders")
{
    TEST_CASE_TEMPLATE("Orders that do not cross rest on their side", Book, OB_BOOKS)
    {
        Book book;
        CHECK(EventList(book.add(buy(1, 99, 10))) == EventList{ack(buy(1, 99, 10))});
        CHECK(EventList(book.add(sell(2, 101, 20))) == EventList{ack(sell(2, 101, 20))});
        CHECK(book.bestBid() == Level{99, 10, 1});
        CHECK(book.bestAsk() == Level{101, 20, 1});
        CHECK(book.orderCount() == 2);
        CHECK(book.find(1) == ob::Order{1, 99, 10, Side::Buy});
    }

    TEST_CASE_TEMPLATE("A buy that crosses the best ask trades at the price of the ask", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 9500, 50));
        CHECK(EventList(book.add(buy(2, 9600, 20))) ==
              EventList{ack(buy(2, 9600, 20)), trade(Side::Buy, 2, 1, 9500, 20)});
        CHECK(book.bestAsk() == Level{9500, 30, 1});
        CHECK_FALSE(book.bestBid().has_value());
    }

    TEST_CASE_TEMPLATE("A sell that crosses the best bid trades at the price of the bid", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 50));
        CHECK(EventList(book.add(sell(2, 90, 20))) ==
              EventList{ack(sell(2, 90, 20)), trade(Side::Sell, 2, 1, 100, 20)});
        CHECK(book.bestBid() == Level{100, 30, 1});
        CHECK_FALSE(book.bestAsk().has_value());
    }

    TEST_CASE_TEMPLATE("Equal prices cross", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 5));
        CHECK(EventList(book.add(buy(2, 100, 5))) == EventList{ack(buy(2, 100, 5)), trade(Side::Buy, 2, 1, 100, 5)});
        CHECK(book.orderCount() == 0);
    }

    TEST_CASE_TEMPLATE("One tick apart does not cross", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 5));
        CHECK(EventList(book.add(buy(2, 99, 5))) == EventList{ack(buy(2, 99, 5))});
        CHECK(book.orderCount() == 2);
    }

    TEST_CASE_TEMPLATE("The unfilled part of a limit order rests at its limit", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 30));
        book.add(buy(2, 101, 50));
        CHECK(book.bestBid() == Level{101, 20, 1});
        CHECK_FALSE(book.bestAsk().has_value());
        CHECK_FALSE(book.find(1).has_value());
    }

    TEST_CASE_TEMPLATE("At one price, the oldest order trades first", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 100, 10));
        book.add(sell(3, 100, 10));
        CHECK(EventList(book.add(buy(4, 100, 25))) == EventList{ack(buy(4, 100, 25)), trade(Side::Buy, 4, 1, 100, 10),
                                                                trade(Side::Buy, 4, 2, 100, 10),
                                                                trade(Side::Buy, 4, 3, 100, 5)});
        CHECK(book.bestAsk() == Level{100, 5, 1});
    }

    TEST_CASE_TEMPLATE("A better price trades first, even if it arrived last", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 102, 10));
        book.add(sell(2, 101, 10));
        book.add(sell(3, 100, 10));
        CHECK(EventList(book.add(buy(4, 102, 30))) == EventList{ack(buy(4, 102, 30)), trade(Side::Buy, 4, 3, 100, 10),
                                                                trade(Side::Buy, 4, 2, 101, 10),
                                                                trade(Side::Buy, 4, 1, 102, 10)});
    }

    TEST_CASE_TEMPLATE("A sell sweeps the bids from the highest price down", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 98, 10));
        book.add(buy(2, 100, 10));
        book.add(buy(3, 99, 10));
        CHECK(EventList(book.add(sell(4, 98, 30))) == EventList{ack(sell(4, 98, 30)), trade(Side::Sell, 4, 2, 100, 10),
                                                                trade(Side::Sell, 4, 3, 99, 10),
                                                                trade(Side::Sell, 4, 1, 98, 10)});
    }

    TEST_CASE_TEMPLATE("A sweep stops at the limit price and rests there", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 101, 10));
        book.add(sell(3, 102, 10));
        CHECK(EventList(book.add(buy(4, 101, 50))) ==
              EventList{ack(buy(4, 101, 50)), trade(Side::Buy, 4, 1, 100, 10), trade(Side::Buy, 4, 2, 101, 10)});
        CHECK(book.bestBid() == Level{101, 30, 1});
        CHECK(book.bestAsk() == Level{102, 10, 1});
    }

    TEST_CASE_TEMPLATE("A partly filled order keeps its place in the queue", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 100, 10));
        book.add(buy(3, 100, 4));
        CHECK(EventList(book.add(buy(4, 100, 8))) ==
              EventList{ack(buy(4, 100, 8)), trade(Side::Buy, 4, 1, 100, 6), trade(Side::Buy, 4, 2, 100, 2)});
    }

    TEST_CASE_TEMPLATE("Volumes add up beyond 32 bits", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 4'000'000'000));
        book.add(buy(2, 100, 4'000'000'000));
        CHECK(book.bestBid() == Level{100, 8'000'000'000, 2});
    }
}

TEST_SUITE("market and IOC orders")
{
    TEST_CASE_TEMPLATE("A market order takes any price until it is filled", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 50'000, 10));
        const auto order = as(OrderType::Market, buy(3, 0, 15));
        CHECK(EventList(book.add(order)) ==
              EventList{ack(order), trade(Side::Buy, 3, 1, 100, 10), trade(Side::Buy, 3, 2, 50'000, 5)});
        CHECK(book.bestAsk() == Level{50'000, 5, 1});
    }

    TEST_CASE_TEMPLATE("The rest of a market order never enters the book", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        const auto order = as(OrderType::Market, sell(2, 0, 25));
        CHECK(EventList(book.add(order)) ==
              EventList{ack(order), trade(Side::Sell, 2, 1, 100, 10), cancelled(order, 15)});
        CHECK(book.orderCount() == 0);
    }

    TEST_CASE_TEMPLATE("The price of a market order is ignored", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        const auto order = as(OrderType::Market, buy(2, -5, 10));
        CHECK(EventList(book.add(order)) ==
              EventList{ack(as(OrderType::Market, buy(2, 0, 10))), trade(Side::Buy, 2, 1, 100, 10)});
    }

    TEST_CASE_TEMPLATE("An IOC order respects its limit, then cancels the rest", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 101, 10));
        const auto order = as(OrderType::ImmediateOrCancel, buy(3, 100, 15));
        CHECK(EventList(book.add(order)) ==
              EventList{ack(order), trade(Side::Buy, 3, 1, 100, 10), cancelled(order, 5)});
        CHECK_FALSE(book.bestBid().has_value());
        CHECK(book.bestAsk() == Level{101, 10, 1});
    }

    TEST_CASE_TEMPLATE("A filled IOC order produces no cancel", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        const auto order = as(OrderType::ImmediateOrCancel, sell(2, 100, 10));
        CHECK(EventList(book.add(order)) == EventList{ack(order), trade(Side::Sell, 2, 1, 100, 10)});
    }
}

TEST_SUITE("cancel")
{
    TEST_CASE_TEMPLATE("Cancelling the only order of a level removes the level", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        book.add(buy(2, 99, 10));
        CHECK(EventList(book.cancel(1)) == EventList{cancelled(buy(1, 100, 10), 10)});
        CHECK(book.bestBid() == Level{99, 10, 1});
        CHECK(book.orderCount() == 1);
    }

    TEST_CASE_TEMPLATE("Cancelling in the middle of a queue keeps the order of the others", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 100, 10));
        book.add(sell(3, 100, 10));
        book.cancel(2);
        CHECK(book.bestAsk() == Level{100, 20, 2});
        CHECK(EventList(book.add(buy(4, 100, 20))) ==
              EventList{ack(buy(4, 100, 20)), trade(Side::Buy, 4, 1, 100, 10), trade(Side::Buy, 4, 3, 100, 10)});
    }

    TEST_CASE_TEMPLATE("Cancelling a partly filled order reports what was left", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(buy(2, 100, 4));
        CHECK(EventList(book.cancel(1)) == EventList{cancelled(sell(1, 100, 10), 6)});
        CHECK(book.orderCount() == 0);
    }

    TEST_CASE_TEMPLATE("Cancelling an unknown, filled or already cancelled order is refused", Book, OB_BOOKS)
    {
        Book book;
        CHECK(EventList(book.cancel(7)) == EventList{rejected(7, RejectReason::UnknownId)});
        book.add(sell(1, 100, 10));
        book.add(buy(2, 100, 10));
        CHECK(EventList(book.cancel(1)) == EventList{rejected(1, RejectReason::UnknownId)});
        CHECK(EventList(book.cancel(2)) == EventList{rejected(2, RejectReason::UnknownId)});
        book.add(buy(3, 100, 10));
        book.cancel(3);
        CHECK(EventList(book.cancel(3)) == EventList{rejected(3, RejectReason::UnknownId)});
    }
}

TEST_SUITE("modify")
{
    TEST_CASE_TEMPLATE("Lowering the quantity keeps the priority", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 100, 10));
        CHECK(EventList(book.modify(1, 100, 4)) == EventList{ack(sell(1, 100, 4))});
        CHECK(book.bestAsk() == Level{100, 14, 2});
        CHECK(EventList(book.add(buy(3, 100, 5))) ==
              EventList{ack(buy(3, 100, 5)), trade(Side::Buy, 3, 1, 100, 4), trade(Side::Buy, 3, 2, 100, 1)});
    }

    TEST_CASE_TEMPLATE("Raising the quantity loses the priority", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 100, 10));
        CHECK(EventList(book.modify(1, 100, 15)) == EventList{ack(sell(1, 100, 15))});
        CHECK(book.bestAsk() == Level{100, 25, 2});
        CHECK(EventList(book.add(buy(3, 100, 5))) == EventList{ack(buy(3, 100, 5)), trade(Side::Buy, 3, 2, 100, 5)});
    }

    TEST_CASE_TEMPLATE("Changing the price loses the priority, even after coming back", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        book.add(buy(2, 100, 10));
        book.modify(1, 99, 10);
        CHECK(depthOf(book, Side::Buy) == std::vector{Level{100, 10, 1}, Level{99, 10, 1}});
        book.modify(1, 100, 10);
        CHECK(EventList(book.add(sell(3, 100, 5))) == EventList{ack(sell(3, 100, 5)), trade(Side::Sell, 3, 2, 100, 5)});
    }

    TEST_CASE_TEMPLATE("Changing the price loses the priority, even with a lower quantity", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        book.add(buy(2, 99, 10));
        book.modify(1, 99, 5);
        CHECK(EventList(book.add(sell(3, 99, 5))) == EventList{ack(sell(3, 99, 5)), trade(Side::Sell, 3, 2, 99, 5)});
    }

    TEST_CASE_TEMPLATE("Sending the same values again changes nothing", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        book.add(buy(2, 100, 10));
        CHECK(EventList(book.modify(1, 100, 10)) == EventList{ack(buy(1, 100, 10))});
        CHECK(EventList(book.add(sell(3, 100, 5))) == EventList{ack(sell(3, 100, 5)), trade(Side::Sell, 3, 1, 100, 5)});
    }

    TEST_CASE_TEMPLATE("A new price that crosses trades at once, and the rest stays in the book", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 98, 10));
        book.add(sell(2, 100, 4));
        CHECK(EventList(book.modify(1, 100, 10)) == EventList{ack(buy(1, 100, 10)), trade(Side::Buy, 1, 2, 100, 4)});
        CHECK(book.bestBid() == Level{100, 6, 1});
        CHECK_FALSE(book.bestAsk().has_value());
        CHECK(book.find(1) == ob::Order{1, 100, 6, Side::Buy});
    }

    TEST_CASE_TEMPLATE("An order filled by its own modification leaves the book", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 98, 10));
        book.add(sell(2, 100, 10));
        book.modify(1, 100, 10);
        CHECK(book.orderCount() == 0);
    }

    TEST_CASE_TEMPLATE("After a partial fill, the new quantity is the open one", Book, OB_BOOKS)
    {
        Book book;
        book.add(sell(1, 100, 10));
        book.add(sell(2, 100, 10));
        book.add(buy(3, 100, 6)); // Order 1 has 4 left: asking for 5 is an increase.
        book.modify(1, 100, 5);
        CHECK(EventList(book.add(buy(4, 100, 1))) == EventList{ack(buy(4, 100, 1)), trade(Side::Buy, 4, 2, 100, 1)});
    }
}

TEST_SUITE("rejections")
{
    TEST_CASE_TEMPLATE("A zero quantity is refused", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        CHECK(EventList(book.add(buy(2, 100, 0))) == EventList{rejected(2, RejectReason::ZeroQuantity)});
        CHECK(EventList(book.modify(1, 100, 0)) == EventList{rejected(1, RejectReason::ZeroQuantity)});
        CHECK(book.bestBid() == Level{100, 10, 1});
    }

    TEST_CASE_TEMPLATE("Both ends of the price range are valid, one tick outside is refused", Book, OB_BOOKS)
    {
        Book book(ob::BookConfig{.minPrice = 10, .maxPrice = 20, .maxOrders = 8});
        book.add(buy(1, 10, 1));
        book.add(sell(2, 20, 1));
        CHECK(book.orderCount() == 2);
        CHECK(EventList(book.add(buy(3, 9, 1))) == EventList{rejected(3, RejectReason::PriceOutOfRange)});
        CHECK(EventList(book.add(sell(3, 21, 1))) == EventList{rejected(3, RejectReason::PriceOutOfRange)});
        CHECK(EventList(book.modify(1, 21, 1)) == EventList{rejected(1, RejectReason::PriceOutOfRange)});
        CHECK(book.bestBid() == Level{10, 1, 1});
    }

    TEST_CASE_TEMPLATE("The id of a resting order cannot be used again", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        CHECK(EventList(book.add(sell(1, 100, 10))) == EventList{rejected(1, RejectReason::DuplicateId)});
        CHECK(EventList(book.add(as(OrderType::Market, sell(1, 0, 10)))) ==
              EventList{rejected(1, RejectReason::DuplicateId)});
        CHECK(book.bestBid() == Level{100, 10, 1});
    }

    TEST_CASE_TEMPLATE("The id of an order that left the book is free", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 100, 10));
        book.cancel(1);
        CHECK(EventList(book.add(sell(1, 105, 3))) == EventList{ack(sell(1, 105, 3))});
        CHECK(book.bestAsk() == Level{105, 3, 1});
    }

    TEST_CASE_TEMPLATE("Modifying an unknown order is refused", Book, OB_BOOKS)
    {
        Book book;
        CHECK(EventList(book.modify(9, 100, 10)) == EventList{rejected(9, RejectReason::UnknownId)});
    }

    TEST_CASE_TEMPLATE("A full book refuses limit orders but still trades", Book, OB_BOOKS)
    {
        Book book(ob::BookConfig{.minPrice = 1, .maxPrice = 200, .maxOrders = 2});
        book.add(sell(1, 100, 10));
        book.add(sell(2, 101, 10));
        CHECK(EventList(book.add(buy(3, 100, 10))) == EventList{rejected(3, RejectReason::BookFull)});

        const auto order = as(OrderType::ImmediateOrCancel, buy(3, 101, 25));
        CHECK(EventList(book.add(order)) == EventList{ack(order), trade(Side::Buy, 3, 1, 100, 10),
                                                      trade(Side::Buy, 3, 2, 101, 10), cancelled(order, 5)});
        CHECK(EventList(book.add(buy(4, 100, 1))) == EventList{ack(buy(4, 100, 1))});
    }

    TEST_CASE_TEMPLATE("When several checks fail, the first one is reported", Book, OB_BOOKS)
    {
        Book book(ob::BookConfig{.minPrice = 1, .maxPrice = 200, .maxOrders = 1});
        book.add(buy(1, 100, 10));
        CHECK(EventList(book.add(buy(1, 999, 0))) == EventList{rejected(1, RejectReason::ZeroQuantity)});
        CHECK(EventList(book.add(buy(1, 999, 1))) == EventList{rejected(1, RejectReason::PriceOutOfRange)});
        CHECK(EventList(book.add(buy(1, 100, 1))) == EventList{rejected(1, RejectReason::DuplicateId)});
        CHECK(EventList(book.modify(9, 999, 0)) == EventList{rejected(9, RejectReason::ZeroQuantity)});
        CHECK(EventList(book.modify(9, 999, 1)) == EventList{rejected(9, RejectReason::PriceOutOfRange)});
    }
}

TEST_SUITE("market data")
{
    TEST_CASE_TEMPLATE("Depth lists the levels from the best price, with totals", Book, OB_BOOKS)
    {
        Book book;
        book.add(buy(1, 98, 10));
        book.add(buy(2, 100, 20));
        book.add(buy(3, 100, 5));
        book.add(sell(4, 103, 7));
        book.add(sell(5, 101, 1));
        CHECK(depthOf(book, Side::Buy) == std::vector{Level{100, 25, 2}, Level{98, 10, 1}});
        CHECK(depthOf(book, Side::Sell) == std::vector{Level{101, 1, 1}, Level{103, 7, 1}});
    }

    TEST_CASE_TEMPLATE("Depth stops at the size of the output", Book, OB_BOOKS)
    {
        Book book;
        for (ob::OrderId id = 1; id <= 5; ++id)
            book.add(sell(id, 100 + static_cast<ob::Price>(id), 1));
        std::array<Level, 2> top{};
        CHECK(book.depth(Side::Sell, top) == 2);
        CHECK(top[0].price == 101);
        CHECK(top[1].price == 102);
        CHECK(book.depth(Side::Sell, {}) == 0);
    }
}
