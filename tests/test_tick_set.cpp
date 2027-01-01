#include "ob/random.hpp"
#include "ob/tick_set.hpp"

#include <doctest/doctest.h>

#include <iterator>
#include <set>
#include <stdexcept>

TEST_SUITE("tick set")
{
    TEST_CASE("An empty set has no neighbour in either direction")
    {
        const ob::TickSet set(20'000);
        CHECK(set.after(0) == 20'000);
        CHECK(set.before(19'999) == -1);
    }

    TEST_CASE("Neighbours are found across every distance")
    {
        ob::TickSet set(1'000'000);
        for (const ob::Tick tick : {0, 1, 63, 64, 4'095, 4'096, 262'144, 999'999})
            set.insert(tick);
        CHECK(set.after(0) == 1);
        CHECK(set.after(1) == 63);
        CHECK(set.after(63) == 64);
        CHECK(set.after(64) == 4'095);
        CHECK(set.after(4'096) == 262'144);
        CHECK(set.after(262'144) == 999'999);
        CHECK(set.after(999'999) == 1'000'000);
        CHECK(set.before(999'999) == 262'144);
        CHECK(set.before(262'144) == 4'096);
        CHECK(set.before(4'095) == 64);
        CHECK(set.before(0) == -1);
    }

    TEST_CASE("Same answers as std::set on random operations, for sizes around the powers of 64")
    {
        ob::Pcg32 random(3);
        for (const int size : {1, 2, 63, 64, 65, 4'095, 4'096, 4'097, 262'145}) {
            CAPTURE(size);
            ob::TickSet        set(size);
            std::set<ob::Tick> expected;
            int                differences = 0;
            for (int i = 0; i < 20'000; ++i) {
                const ob::Tick tick = random.below(static_cast<std::uint32_t>(size));
                // The set fills up, then empties: dense and sparse states are both visited.
                if (random.below(20'000) >= static_cast<std::uint32_t>(i)) {
                    set.insert(tick);
                    expected.insert(tick);
                } else {
                    const ob::Tick present = expected.empty() ? tick : *expected.begin();
                    set.erase(present);
                    expected.erase(present);
                }
                const auto above = expected.upper_bound(tick);
                const auto below = expected.lower_bound(tick);
                differences += set.after(tick) != (above == expected.end() ? size : *above) ? 1 : 0;
                differences += set.before(tick) != (below == expected.begin() ? -1 : *std::prev(below)) ? 1 : 0;
            }
            CHECK(differences == 0);
        }
    }

    TEST_CASE("An empty or oversized range is refused")
    {
        CHECK_THROWS_AS(ob::TickSet(0), std::invalid_argument);
        CHECK_THROWS_AS(ob::TickSet(-5), std::invalid_argument);
        CHECK_THROWS_AS(ob::TickSet((1 << 24) + 1), std::invalid_argument);
    }
}
