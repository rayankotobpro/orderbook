#include "ob/types.hpp"

#include <doctest/doctest.h>

using ob::Side;

TEST_SUITE("types")
{
    TEST_CASE("Each side trades against the other one")
    {
        CHECK(ob::opposite(Side::Buy) == Side::Sell);
        CHECK(ob::opposite(Side::Sell) == Side::Buy);
    }

    TEST_CASE("Sides have a readable name")
    {
        CHECK(ob::sideName(Side::Buy) == "Buy");
        CHECK(ob::sideName(Side::Sell) == "Sell");
    }
}
