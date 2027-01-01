#pragma once

#include "ob/events.hpp"
#include "ob/types.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ob
{
    // Order-dependent 64-bit hash of a sequence of events or levels. Two replays with the same hash gave the same
    // answers in the same order. Not cryptographic: it only makes accidental collisions vanishingly unlikely.
    class EventHasher
    {
    public:
        // Mixes one 64-bit word into the hash.
        void add(std::uint64_t word) noexcept
        {
            // splitmix64 finalizer on the word, then a multiply-rotate step that makes the result depend on order.
            word ^= word >> 30u;
            word *= 0xbf58476d1ce4e5b9ULL;
            word ^= word >> 27u;
            word *= 0x94d049bb133111ebULL;
            word ^= word >> 31u;
            m_value = std::rotl((m_value ^ word) * 0x9e3779b97f4a7c15ULL, 29);
        }

        // Mixes every field of an event.
        void add(const Event& event) noexcept
        {
            add(event.id);
            add(event.makerId);
            add(static_cast<std::uint64_t>(event.price));
            add(std::uint64_t{event.qty} << 32u | std::uint64_t{static_cast<std::uint8_t>(event.type)} << 16u |
                std::uint64_t{static_cast<std::uint8_t>(event.side)} << 8u |
                std::uint64_t{static_cast<std::uint8_t>(event.reason)});
        }

        // Mixes every level of a book, both sides. Allocates: not for the hot path.
        template <typename Book>
        void addLevels(const Book& book, const BookConfig& config)
        {
            std::vector<Level> levels(static_cast<std::size_t>(config.maxPrice - config.minPrice + 1));
            for (const Side side : {Side::Buy, Side::Sell}) {
                const std::size_t count = book.depth(side, levels);
                add(count);
                for (std::size_t i = 0; i < count; ++i) {
                    add(static_cast<std::uint64_t>(levels[i].price));
                    add(levels[i].volume);
                    add(std::uint64_t{levels[i].orders});
                }
            }
        }

        // Hash of everything added so far.
        [[nodiscard]] std::uint64_t value() const noexcept { return m_value; }

    private:
        std::uint64_t m_value = 0x6a09e667f3bcc908ULL; // Running hash (starts from an arbitrary non-zero constant).
    };
}
