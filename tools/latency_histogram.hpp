#pragma once

#include <hdr/hdr_histogram.h>

#include <cstdint>
#include <memory>
#include <new>

// Latency distribution with 3 significant digits, whatever the magnitude (HdrHistogram). Recording never allocates.
class LatencyHistogram
{
public:
    LatencyHistogram()
    {
        hdr_histogram* histogram = nullptr;
        if (hdr_init(1, kMaxTicks, 3, &histogram) != 0)
            throw std::bad_alloc();
        m_histogram.reset(histogram);
    }

    // Adds one latency, in clock ticks. Values above the maximum are counted as the maximum.
    void record(std::uint64_t ticks) noexcept
    {
        const auto value = static_cast<std::int64_t>(ticks);
        hdr_record_value(m_histogram.get(), value < kMaxTicks ? value : kMaxTicks);
    }

    // Adds all the latencies of another histogram.
    void add(const LatencyHistogram& other) noexcept { hdr_add(m_histogram.get(), other.m_histogram.get()); }

    // Number of latencies recorded.
    [[nodiscard]] std::int64_t count() const noexcept { return m_histogram->total_count; }

    // Latency that the given percentage of the messages did not exceed, in ticks.
    [[nodiscard]] std::int64_t percentile(double percentage) const noexcept
    {
        return hdr_value_at_percentile(m_histogram.get(), percentage);
    }

    // Longest latency, in ticks.
    [[nodiscard]] std::int64_t max() const noexcept { return hdr_max(m_histogram.get()); }

    // Calls visit(ticks, count) for every non-empty bucket, in increasing order.
    template <typename Visitor>
    void forEachBucket(Visitor visit) const
    {
        hdr_iter iterator{};
        hdr_iter_recorded_init(&iterator, m_histogram.get());
        while (hdr_iter_next(&iterator))
            visit(iterator.value, iterator.count);
    }

private:
    static constexpr std::int64_t kMaxTicks = 100'000'000'000; // Tens of seconds: far above any latency.

    // Frees the C structure.
    struct Closer
    {
        void operator()(hdr_histogram* histogram) const noexcept { hdr_close(histogram); }
    };

    std::unique_ptr<hdr_histogram, Closer> m_histogram; // Owned C histogram.
};
