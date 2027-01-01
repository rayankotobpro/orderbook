#include "book_test_utils.hpp"
#include "ob/book_baseline.hpp"
#include "ob/book_fast.hpp"
#include "ob/book_reference.hpp"
#include "ob/random.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

using ob::OrderType;
using ob::Side;

namespace
{
#pragma region Random requests

    enum class RequestType : std::uint8_t
    {
        Add,
        Cancel,
        Modify,
    };

    struct Request
    {
        RequestType  type = RequestType::Add;
        ob::NewOrder order; // Cancel uses the id only; modify uses the id, the price and the quantity.
    };

    constexpr ob::BookConfig kConfig{.minPrice = 1'000, .maxPrice = 1'100, .maxOrders = 80};
    constexpr std::uint32_t  kIdCount = 300; // Few ids: they are reused, and duplicates and unknown ids are common.

    // Draws a request around a price that wanders inside the range, so that every price gets used.
    Request randomRequest(ob::Pcg32& random, ob::Price& mid)
    {
        if (random.below(100) == 0)
            mid = kConfig.minPrice + random.below(101);

        Request request;
        request.order.id   = 1 + random.below(kIdCount);
        request.order.side = random.below(2) == 0 ? Side::Buy : Side::Sell;
        // Buys lean below the middle and sells above: a third of the prices cross, the others build the book.
        const ob::Price offset = random.below(21);
        request.order.price    = request.order.side == Side::Buy ? mid + 5 - offset : mid - 5 + offset;
        request.order.qty      = random.below(50) == 0 ? 0 : 1 + random.below(100);

        const std::uint32_t draw = random.below(100);
        if (draw < 25)
            request.type = RequestType::Cancel;
        else if (draw < 40)
            request.type = RequestType::Modify;
        else if (draw < 45)
            request.order.type = OrderType::Market;
        else if (draw < 52)
            request.order.type = OrderType::ImmediateOrCancel;
        return request;
    }

    template <typename Book>
    ob::Events apply(Book& book, const Request& request)
    {
        switch (request.type) {
        case RequestType::Cancel:
            return book.cancel(request.order.id);
        case RequestType::Modify:
            return book.modify(request.order.id, request.order.price, request.order.qty);
        case RequestType::Add:
            break;
        }
        return book.add(request.order);
    }

#pragma endregion

#pragma region Comparison

    // Compares everything visible from outside: all levels of both sides, then every order.
    template <typename Expected, typename Actual>
    bool haveSameState(const Expected& expected, const Actual& actual)
    {
        std::array<ob::Level, 101> expectedLevels{};
        std::array<ob::Level, 101> actualLevels{};
        for (const Side side : {Side::Buy, Side::Sell})
            if (expected.depth(side, expectedLevels) != actual.depth(side, actualLevels) ||
                expectedLevels != actualLevels)
                return false;
        for (ob::OrderId id = 1; id <= kIdCount; ++id)
            if (expected.find(id) != actual.find(id))
                return false;
        return expected.orderCount() == actual.orderCount();
    }

    // Sends the same random requests to the oracle and to another book, and stops at the first difference.
    template <typename Book>
    void compareWithReference(std::uint64_t seed, int requestCount)
    {
        ob::Pcg32         random(seed);
        ob::Price         mid = 1'050;
        ob::ReferenceBook reference(kConfig);
        Book              book(kConfig);

        std::map<ob::EventType, int>    eventCounts;
        std::map<ob::RejectReason, int> reasonCounts;

        for (int i = 0; i < requestCount; ++i) {
            const Request    request  = randomRequest(random, mid);
            const ob::Events expected = apply(reference, request);
            const ob::Events actual   = apply(book, request);

            // Checked by hand first: one doctest assertion per request would dominate the run time.
            if (!std::ranges::equal(expected, actual)) {
                CAPTURE(seed);
                CAPTURE(i);
                REQUIRE(obtest::EventList(actual) == obtest::EventList(expected));
            }
            const auto bid = reference.bestBid();
            const auto ask = reference.bestAsk();
            if (bid != book.bestBid() || ask != book.bestAsk())
                FAIL("best prices differ after request ", i, " of seed ", seed);
            if (bid && ask && bid->price >= ask->price)
                FAIL("the book is crossed after request ", i, " of seed ", seed);
            if (i % 256 == 0 && !haveSameState(reference, book))
                FAIL("book contents differ after request ", i, " of seed ", seed);

            for (const ob::Event& event : expected) {
                ++eventCounts[event.type];
                ++reasonCounts[event.reason];
            }
        }
        CHECK(haveSameState(reference, book));

        // The comparison only proves something if the requests reach every rule often.
        for (const auto type :
             {ob::EventType::Ack, ob::EventType::Trade, ob::EventType::Cancel, ob::EventType::Reject}) {
            CAPTURE(ob::eventTypeName(type));
            CHECK(eventCounts[type] > requestCount / 20);
        }
        for (const auto reason :
             {ob::RejectReason::ZeroQuantity, ob::RejectReason::PriceOutOfRange, ob::RejectReason::DuplicateId,
              ob::RejectReason::UnknownId, ob::RejectReason::BookFull}) {
            CAPTURE(ob::rejectReasonName(reason));
            CHECK(reasonCounts[reason] > requestCount / 1'000);
        }
    }

#pragma endregion
}

TEST_SUITE("differential")
{
    TEST_CASE("The baseline gives the same answers as the reference on 1 M random requests")
    {
        compareWithReference<ob::BaselineBook>(1, 1'000'000);
    }

    TEST_CASE("The fast book gives the same answers as the reference on 1 M random requests")
    {
        compareWithReference<ob::FastBook>(2, 1'000'000);
    }
}
