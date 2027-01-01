#pragma once

#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace ob
{
    // Position of a price in an array of levels: 0 is the lowest price. Signed, for "before the first level".
    using Tick = std::int64_t;

    // Set of ticks that finds its next or previous element without a scan. One bit per tick, then one bit per word of
    // 64 ticks, and so on: four layers cover 16 million prices, and a search reads at most two words of each.
    class TickSet
    {
    public:
        // Accepts the ticks 0 to tickCount - 1. Throws std::invalid_argument if there are none, or too many.
        explicit TickSet(Tick tickCount)
            : m_tickCount(tickCount)
        {
            if (tickCount <= 0 || tickCount > kMaxTicks)
                throw std::invalid_argument("unusable number of prices");
            auto bits = static_cast<std::size_t>(tickCount);
            for (std::vector<std::uint64_t>& layer : m_layers) {
                bits = (bits + 63) / 64;
                layer.resize(bits);
            }
        }

        // Adds a tick.
        void insert(Tick tick) noexcept
        {
            auto position = static_cast<std::size_t>(tick);
            for (std::vector<std::uint64_t>& layer : m_layers) {
                std::uint64_t& word     = layer[position / 64];
                const bool     wasEmpty = word == 0;
                word |= std::uint64_t{1} << (position % 64);
                if (!wasEmpty)
                    return; // The layers above already know this word.
                position /= 64;
            }
        }

        // Removes a tick.
        void erase(Tick tick) noexcept
        {
            auto position = static_cast<std::size_t>(tick);
            for (std::vector<std::uint64_t>& layer : m_layers) {
                std::uint64_t& word = layer[position / 64];
                word &= ~(std::uint64_t{1} << (position % 64));
                if (word != 0)
                    return; // The word still counts for the layers above.
                position /= 64;
            }
        }

        // Lowest tick of the set above the given one, or the number of ticks if there is none.
        [[nodiscard]] Tick after(Tick tick) const noexcept
        {
            auto position = static_cast<std::size_t>(tick);
            for (std::size_t i = 0; i < m_layers.size(); ++i) {
                // Two shifts, because shifting a word by 64 at once is undefined.
                const std::uint64_t above = (word(i, position / 64) >> (position % 64)) >> 1;
                if (above != 0) {
                    position += 1 + static_cast<std::size_t>(std::countr_zero(above));
                    while (i-- > 0)
                        position = position * 64 + static_cast<std::size_t>(std::countr_zero(word(i, position)));
                    return static_cast<Tick>(position);
                }
                position /= 64;
            }
            return m_tickCount;
        }

        // Highest tick of the set below the given one, or -1 if there is none.
        [[nodiscard]] Tick before(Tick tick) const noexcept
        {
            auto position = static_cast<std::size_t>(tick);
            for (std::size_t i = 0; i < m_layers.size(); ++i) {
                const std::uint64_t below = word(i, position / 64) & ((std::uint64_t{1} << (position % 64)) - 1);
                if (below != 0) {
                    position = position / 64 * 64 + highestBit(below);
                    while (i-- > 0)
                        position = position * 64 + highestBit(word(i, position));
                    return static_cast<Tick>(position);
                }
                position /= 64;
            }
            return -1;
        }

    private:
        static constexpr Tick kMaxTicks = Tick{1} << 24; // 64^4.

        [[nodiscard]] std::uint64_t word(std::size_t layer, std::size_t index) const noexcept
        {
            return m_layers[layer][index];
        }

        [[nodiscard]] static std::size_t highestBit(std::uint64_t word) noexcept
        {
            return 63 - static_cast<std::size_t>(std::countl_zero(word));
        }

        Tick                                      m_tickCount; // Size of the range.
        std::array<std::vector<std::uint64_t>, 4> m_layers;    // From the ticks up to a single word.
    };
}
