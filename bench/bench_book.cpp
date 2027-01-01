#include "ob/book_baseline.hpp"
#include "ob/book_fast.hpp"
#include "ob/random.hpp"
#include "ob/types.hpp"

#include <benchmark/benchmark.h>

#include <chrono>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

// Cost of each operation alone, on a book of realistic size. One iteration times a batch of operations with a single
// pair of clock readings, then puts the book back in its initial state outside of the timed section.
namespace
{
#pragma region Fixture

    constexpr ob::BookConfig kConfig{.minPrice = 1, .maxPrice = 20'000, .maxOrders = 65'536};
    constexpr ob::Price      kMid        = 10'000;    // Bids rest below, asks above.
    constexpr ob::Price      kLevels     = 200;       // Price levels on each side.
    constexpr std::size_t    kResting    = 10'000;    // Orders resting before each batch.
    constexpr std::size_t    kBatch      = 1'000;     // Operations timed together.
    constexpr ob::Qty        kQty        = 100;       // Quantity of every order.
    constexpr ob::OrderId    kFirstBatch = 1'000'000; // Ids used by the orders of a batch.

    ob::NewOrder passiveOrder(ob::Pcg32& random, ob::OrderId id)
    {
        const ob::Price distance = 1 + random.below(static_cast<std::uint32_t>(kLevels));
        const bool      isBuy    = random.below(2) == 0;
        return {.id    = id,
                .side  = isBuy ? ob::Side::Buy : ob::Side::Sell,
                .price = isBuy ? kMid - distance : kMid + distance,
                .qty   = kQty};
    }

    // Book with kResting orders, ids 1 to kResting.
    template <typename Book>
    std::unique_ptr<Book> makeBook(ob::Pcg32& random)
    {
        auto book = std::make_unique<Book>(kConfig);
        for (ob::OrderId id = 1; id <= kResting; ++id)
            book->add(passiveOrder(random, id));
        return book;
    }

    // kBatch distinct ids of resting orders, in random order: neighbours in the batch are not neighbours in memory.
    std::vector<ob::OrderId> pickIds(ob::Pcg32& random)
    {
        std::vector<ob::OrderId> ids(kResting);
        for (std::size_t i = 0; i < ids.size(); ++i)
            ids[i] = i + 1;
        for (std::size_t i = 0; i < kBatch; ++i)
            std::swap(ids[i], ids[i + random.below(static_cast<std::uint32_t>(ids.size() - i))]);
        ids.resize(kBatch);
        return ids;
    }

    // Resting orders with these ids, to restore them after a batch.
    template <typename Book>
    std::vector<ob::Order> collectOrders(const Book& book, const std::vector<ob::OrderId>& ids)
    {
        std::vector<ob::Order> orders;
        orders.reserve(ids.size());
        for (const ob::OrderId id : ids)
            if (const auto order = book.find(id))
                orders.push_back(*order);
        return orders;
    }

    // Times batches of operations and publishes the time of one operation as the "ns_per_op" counter.
    class BatchTimer
    {
    public:
        explicit BatchTimer(benchmark::State& state)
            : m_state(state)
        {
        }
        ~BatchTimer()
        {
            const auto operations         = static_cast<double>(m_state.iterations()) * static_cast<double>(kBatch);
            m_state.counters["ns_per_op"] = m_seconds * 1e9 / operations;
        }
        BatchTimer(const BatchTimer&)            = delete;
        BatchTimer& operator=(const BatchTimer&) = delete;

        // Calls operation(0) to operation(kBatch - 1) and records the elapsed time.
        template <typename Operation>
        void time(Operation operation)
        {
            const auto begin = std::chrono::steady_clock::now();
            for (std::size_t i = 0; i < kBatch; ++i)
                benchmark::DoNotOptimize(operation(i));
            const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - begin;
            m_state.SetIterationTime(elapsed.count());
            m_seconds += elapsed.count();
        }

    private:
        benchmark::State& m_state;         // Benchmark being run.
        double            m_seconds = 0.0; // Total time of the batches.
    };

#pragma endregion

#pragma region Operations

    // Limit order that rests on an existing level.
    template <typename Book>
    void BM_Add(benchmark::State& state)
    {
        ob::Pcg32                 random(1);
        const auto                book = makeBook<Book>(random);
        std::vector<ob::NewOrder> orders;
        orders.reserve(kBatch);
        for (std::size_t i = 0; i < kBatch; ++i)
            orders.push_back(passiveOrder(random, kFirstBatch + i));

        BatchTimer timer(state);
        for ([[maybe_unused]] auto _ : state) {
            timer.time([&](std::size_t i) { return book->add(orders[i]).size(); });
            for (const ob::NewOrder& order : orders)
                book->cancel(order.id);
        }
    }

    // Cancel of an order somewhere in the book.
    template <typename Book>
    void BM_Cancel(benchmark::State& state)
    {
        ob::Pcg32                      random(1);
        const auto                     book   = makeBook<Book>(random);
        const std::vector<ob::OrderId> ids    = pickIds(random);
        const std::vector<ob::Order>   orders = collectOrders(*book, ids);

        BatchTimer timer(state);
        for ([[maybe_unused]] auto _ : state) {
            timer.time([&](std::size_t i) { return book->cancel(ids[i]).size(); });
            for (const ob::Order& order : orders)
                book->add({.id = order.id, .side = order.side, .price = order.price, .qty = order.qty});
        }
    }

    // Quantity decrease, which leaves the order where it is.
    template <typename Book>
    void BM_ModifyQuantity(benchmark::State& state)
    {
        ob::Pcg32                      random(1);
        const auto                     book   = makeBook<Book>(random);
        const std::vector<ob::OrderId> ids    = pickIds(random);
        const std::vector<ob::Order>   orders = collectOrders(*book, ids);

        BatchTimer timer(state);
        for ([[maybe_unused]] auto _ : state) {
            timer.time([&](std::size_t i) { return book->modify(ids[i], orders[i].price, kQty / 2).size(); });
            for (const ob::Order& order : orders)
                book->modify(order.id, order.price, kQty);
        }
    }

    // Market order that fills exactly one resting order.
    template <typename Book>
    void BM_MatchOne(benchmark::State& state)
    {
        ob::Pcg32     random(1);
        const auto    book   = makeBook<Book>(random);
        std::uint64_t nextId = kFirstBatch;

        // Dense asks close to the middle: every batch consumes them, then they are put back.
        const auto refill = [&] {
            for (std::size_t i = 0; i < kBatch; ++i)
                book->add({.id    = nextId++,
                           .side  = ob::Side::Sell,
                           .price = kMid + 1 + static_cast<ob::Price>(i % 10),
                           .qty   = kQty});
        };
        while (book->bestAsk().has_value())
            book->add({.id = 0, .side = ob::Side::Buy, .qty = kQty, .type = ob::OrderType::Market});

        refill();
        BatchTimer timer(state);
        for ([[maybe_unused]] auto _ : state) {
            timer.time([&](std::size_t) {
                return book->add({.id = 0, .side = ob::Side::Buy, .qty = kQty, .type = ob::OrderType::Market}).size();
            });
            refill();
        }
    }

    // Best price of both sides.
    template <typename Book>
    void BM_BestPrices(benchmark::State& state)
    {
        ob::Pcg32  random(1);
        const auto book = makeBook<Book>(random);
        for ([[maybe_unused]] auto _ : state) {
            benchmark::DoNotOptimize(book->bestBid());
            benchmark::DoNotOptimize(book->bestAsk());
        }
    }

#pragma endregion

#define OB_BENCH_BOOK(Book)                                                                                            \
    BENCHMARK_TEMPLATE(BM_Add, Book)->UseManualTime();                                                                 \
    BENCHMARK_TEMPLATE(BM_Cancel, Book)->UseManualTime();                                                              \
    BENCHMARK_TEMPLATE(BM_ModifyQuantity, Book)->UseManualTime();                                                      \
    BENCHMARK_TEMPLATE(BM_MatchOne, Book)->UseManualTime();                                                            \
    BENCHMARK_TEMPLATE(BM_BestPrices, Book)

    OB_BENCH_BOOK(ob::BaselineBook);
    OB_BENCH_BOOK(ob::FastBook);
}
