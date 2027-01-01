#pragma once

#include <cstdint>

namespace ob
{
    // PCG32 pseudo-random generator. Unlike the standard distributions, it gives the same numbers with every
    // compiler, so a seed identifies one exact sequence of orders on every platform.
    class Pcg32
    {
    public:
        explicit Pcg32(std::uint64_t seed) noexcept
        {
            next();
            m_state += seed;
            next();
        }

        // Uniform 32-bit value.
        std::uint32_t next() noexcept
        {
            const std::uint64_t old = m_state;
            m_state                 = old * 6364136223846793005ULL + kIncrement;
            const auto shifted      = static_cast<std::uint32_t>(((old >> 18u) ^ old) >> 27u);
            const auto rotation     = static_cast<std::uint32_t>(old >> 59u);
            return (shifted >> rotation) | (shifted << ((32u - rotation) & 31u));
        }

        // Value in [0, bound), by multiply-shift. The bias is negligible for the small bounds used here.
        std::uint32_t below(std::uint32_t bound) noexcept
        {
            return static_cast<std::uint32_t>((std::uint64_t{next()} * bound) >> 32u);
        }

    private:
        static constexpr std::uint64_t kIncrement = 0xda3e39cb94b95bdbULL; // Any odd constant selects a sequence.

        std::uint64_t m_state = 0; // Position in the sequence.
    };
}
