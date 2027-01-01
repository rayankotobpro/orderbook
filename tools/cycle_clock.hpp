#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iterator>
#include <thread>
#include <vector>

#if defined(__x86_64__) || defined(_M_X64)
    #define OB_HAS_TSC 1
    #if defined(_MSC_VER)
        #include <intrin.h>
    #else
        #include <x86intrin.h>
    #endif
#endif

// Clock for very short intervals. On x86-64 it reads the time stamp counter of the CPU, which ticks at a constant
// rate whatever the current frequency. Elsewhere it falls back on steady_clock.
class CycleClock
{
public:
#pragma region Reading

    // Time before the measured code. The fences keep the CPU from moving work across the reading.
    [[nodiscard]] static std::uint64_t start() noexcept
    {
#if defined(OB_HAS_TSC)
        _mm_lfence();
        const std::uint64_t ticks = __rdtsc();
        _mm_lfence();
        return ticks;
#else
        return steadyNanoseconds();
#endif
    }

    // Time after the measured code. rdtscp waits for the previous instructions to finish.
    [[nodiscard]] static std::uint64_t stop() noexcept
    {
#if defined(OB_HAS_TSC)
        unsigned int        processor = 0;
        const std::uint64_t ticks     = __rdtscp(&processor);
        _mm_lfence();
        return ticks;
#else
        return steadyNanoseconds();
#endif
    }

#pragma endregion

#pragma region Calibration

    // Duration of one tick, measured against steady_clock. Takes 200 ms.
    [[nodiscard]] static double nanosecondsPerTick()
    {
        const std::uint64_t firstTicks = start();
        const std::uint64_t firstTime  = steadyNanoseconds();
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const std::uint64_t lastTicks = stop();
        const std::uint64_t lastTime  = steadyNanoseconds();
        return static_cast<double>(lastTime - firstTime) / static_cast<double>(lastTicks - firstTicks);
    }

    // Ticks measured around nothing (median): the part of every latency that comes from the clock itself.
    [[nodiscard]] static std::uint64_t overhead()
    {
        std::vector<std::uint64_t> samples(10'001);
        for (std::uint64_t& sample : samples) {
            const std::uint64_t begin = start();
            sample                    = stop() - begin;
        }
        const auto middle = samples.begin() + std::ssize(samples) / 2;
        std::nth_element(samples.begin(), middle, samples.end());
        return *middle;
    }

#pragma endregion

private:
    // steady_clock as an integer.
    [[nodiscard]] static std::uint64_t steadyNanoseconds() noexcept
    {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
    }
};
