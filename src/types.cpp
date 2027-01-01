#include "ob/types.hpp"

namespace ob
{
    std::string_view sideName(Side side) noexcept
    {
        return side == Side::Buy ? "Buy" : "Sell";
    }
}
