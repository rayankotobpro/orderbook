#include "ob/book_baseline.hpp"
#include "ob/book_fast.hpp"
#include "ob/flow.hpp"
#include "ob/flow_generator.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <vector>

#if defined(_MSC_VER)
    #include <malloc.h>
#endif

#pragma region Counting operator new

// Every allocation of the program goes through here: the array and nothrow forms call this one by default.
namespace
{
    std::uint64_t allocationCount = 0; // Calls to operator new since the start of the program.

    void* allocate(std::size_t size, std::size_t alignment)
    {
        ++allocationCount;
        size = size == 0 ? 1 : size;
#if defined(_MSC_VER)
        void* const block = _aligned_malloc(size, alignment);
#else
        void* const block = std::aligned_alloc(alignment, (size + alignment - 1) / alignment * alignment);
#endif
        if (block == nullptr)
            throw std::bad_alloc();
        return block;
    }

    void release(void* block) noexcept
    {
#if defined(_MSC_VER)
        _aligned_free(block);
#else
        std::free(block);
#endif
    }
}

void* operator new(std::size_t size)
{
    return allocate(size, __STDCPP_DEFAULT_NEW_ALIGNMENT__);
}
void* operator new(std::size_t size, std::align_val_t alignment)
{
    return allocate(size, static_cast<std::size_t>(alignment));
}
void operator delete(void* block) noexcept
{
    release(block);
}
void operator delete(void* block, std::size_t) noexcept
{
    release(block);
}
void operator delete(void* block, std::align_val_t) noexcept
{
    release(block);
}
void operator delete(void* block, std::size_t, std::align_val_t) noexcept
{
    release(block);
}

#pragma endregion

namespace
{
    // Allocations made by a book once it is built, over a whole flow.
    template <typename Book>
    std::uint64_t allocationsDuringReplay()
    {
        ob::FlowGenerator        generator({.seed = 7, .messageCount = 200'000, .restingOrders = 5'000});
        std::vector<ob::Message> messages(generator.header().messageCount);
        for (ob::Message& message : messages)
            message = generator.next();

        Book                book(generator.header().bookConfig());
        const std::uint64_t before = allocationCount;
        for (const ob::Message& message : messages)
            ob::apply(book, message);
        return allocationCount - before;
    }
}

TEST_SUITE("allocations")
{
    TEST_CASE("The fast book never allocates once it is built")
    {
        CHECK(allocationsDuringReplay<ob::FastBook>() == 0);
    }

    TEST_CASE("The counter works: the baseline allocates for every resting order")
    {
        CHECK(allocationsDuringReplay<ob::BaselineBook>() > 100'000);
    }
}
