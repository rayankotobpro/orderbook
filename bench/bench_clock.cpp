#include <benchmark/benchmark.h>

#include <chrono>

namespace
{
    // Cost of one clock read: the floor under any per-message latency measurement.
    void BM_SteadyClockRead(benchmark::State& state)
    {
        for ([[maybe_unused]] auto _ : state)
            benchmark::DoNotOptimize(std::chrono::steady_clock::now());
    }
    BENCHMARK(BM_SteadyClockRead);
}
