#include "ob/book_baseline.hpp"
#include "ob/book_fast.hpp"
#include "ob/book_reference.hpp"
#include "ob/event_hash.hpp"
#include "ob/flow_file.hpp"
#include "ob/flow_generator.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace
{
#pragma region Helpers

    constexpr ob::FlowConfig kSmallFlow{.seed = 42, .messageCount = 20'000, .restingOrders = 500};

    // File in the temporary directory, deleted at the end of the test. The random part of the name lets several
    // builds run their tests at the same time.
    class TemporaryFile
    {
    public:
        explicit TemporaryFile(const std::string& name)
            : m_path(std::filesystem::temp_directory_path() / (std::to_string(std::random_device{}()) + "_" + name))
        {
        }
        ~TemporaryFile()
        {
            std::error_code ignored;
            std::filesystem::remove(m_path, ignored);
        }
        TemporaryFile(const TemporaryFile&)            = delete;
        TemporaryFile& operator=(const TemporaryFile&) = delete;

        [[nodiscard]] const std::filesystem::path& path() const { return m_path; }

        [[nodiscard]] std::string read() const
        {
            std::ifstream file(m_path, std::ios::binary);
            return {std::istreambuf_iterator<char>(file), {}};
        }

        void write(const std::string& content) const
        {
            std::ofstream(m_path, std::ios::binary | std::ios::trunc) << content;
        }

    private:
        std::filesystem::path m_path;
    };

    std::vector<ob::Message> generate(const ob::FlowConfig& config)
    {
        ob::FlowGenerator        generator(config);
        std::vector<ob::Message> messages(generator.header().messageCount);
        for (ob::Message& message : messages)
            message = generator.next();
        return messages;
    }

    void writeFlow(const std::filesystem::path& path, const ob::FlowConfig& config)
    {
        ob::FlowGenerator generator(config);
        ob::FlowWriter    writer(path, generator.header());
        for (std::uint64_t i = 0; i < generator.header().messageCount; ++i)
            writer.write(generator.next());
        writer.finish();
    }

    // Hash of every event, then of the final book.
    template <typename Book>
    std::uint64_t replayHash(const std::vector<ob::Message>& messages, const ob::BookConfig& config)
    {
        Book            book(config);
        ob::EventHasher hasher;
        for (const ob::Message& message : messages)
            for (const ob::Event& event : ob::apply(book, message))
                hasher.add(event);
        hasher.addLevels(book, config);
        return hasher.value();
    }

#pragma endregion
}

TEST_SUITE("flow generator")
{
    TEST_CASE("The same seed gives the same messages, another seed gives others")
    {
        const auto messages = generate(kSmallFlow);
        CHECK(messages == generate(kSmallFlow));

        ob::FlowConfig other = kSmallFlow;
        other.seed           = 43;
        CHECK(messages != generate(other));
    }

    TEST_CASE("Every request is accepted, and the book stays near its target size")
    {
        ob::FlowGenerator generator(kSmallFlow);
        ob::BaselineBook  book(kSmallFlow.book);
        std::size_t       smallest = kSmallFlow.restingOrders;
        std::size_t       largest  = 0;
        int               trades   = 0;
        int               rejects  = 0;
        for (std::uint64_t i = 0; i < generator.header().messageCount; ++i) {
            const ob::Message message = generator.next();
            for (const ob::Event& event : ob::apply(book, message)) {
                trades += event.type == ob::EventType::Trade ? 1 : 0;
                rejects += event.type == ob::EventType::Reject ? 1 : 0;
            }
            if (i >= generator.header().warmupCount) {
                smallest = std::min(smallest, book.orderCount());
                largest  = std::max(largest, book.orderCount());
            }
        }
        CHECK(rejects == 0);
        CHECK(trades > 1'000);
        CHECK(smallest > kSmallFlow.restingOrders * 8 / 10);
        CHECK(largest < kSmallFlow.restingOrders * 12 / 10);
    }

    TEST_CASE("A flow that does not fit in its book is refused")
    {
        ob::FlowConfig crowded = kSmallFlow;
        crowded.book.maxOrders = 600;
        CHECK_THROWS_AS(ob::FlowGenerator{crowded}, std::invalid_argument);

        ob::FlowConfig narrow = kSmallFlow;
        narrow.book.maxPrice  = 100;
        CHECK_THROWS_AS(ob::FlowGenerator{narrow}, std::invalid_argument);
    }
}

TEST_SUITE("flow file")
{
    TEST_CASE("The same seed gives the same file, byte for byte")
    {
        const TemporaryFile first("ob_test_first.flow");
        const TemporaryFile second("ob_test_second.flow");
        writeFlow(first.path(), kSmallFlow);
        writeFlow(second.path(), kSmallFlow);
        CHECK(first.read().size() == sizeof(ob::FlowHeader) + 20'500 * sizeof(ob::Message));
        CHECK((first.read() == second.read()));
    }

    TEST_CASE("Reading a file gives back what was written")
    {
        const TemporaryFile file("ob_test_roundtrip.flow");
        writeFlow(file.path(), kSmallFlow);

        const ob::FlowReader reader(file.path());
        const auto           expected = generate(kSmallFlow);
        CHECK((reader.header() == ob::FlowGenerator(kSmallFlow).header()));
        CHECK(std::ranges::equal(reader.messages(), expected));
        CHECK(reader.warmup().size() == 500);
        CHECK(reader.measured().size() == 20'000);
    }

    TEST_CASE("Damaged files are refused")
    {
        const TemporaryFile file("ob_test_damaged.flow");
        writeFlow(file.path(), kSmallFlow);
        const std::string valid = file.read();
        const auto        open  = [&] { ob::FlowReader reader(file.path()); };
        CHECK_NOTHROW(open());

        SUBCASE("missing")
        {
            std::filesystem::remove(file.path());
        }
        SUBCASE("empty")
        {
            file.write("");
        }
        SUBCASE("shorter than a header")
        {
            file.write(valid.substr(0, 40));
        }
        SUBCASE("cut in the middle of a message")
        {
            file.write(valid.substr(0, valid.size() - 5));
        }
        SUBCASE("cut between two messages")
        {
            file.write(valid.substr(0, valid.size() - sizeof(ob::Message)));
        }
        SUBCASE("another format")
        {
            std::string damaged = valid;
            damaged[0]          = 'X';
            file.write(damaged);
        }
        SUBCASE("unknown message type")
        {
            std::string damaged                                           = valid;
            damaged[sizeof(ob::FlowHeader) + offsetof(ob::Message, type)] = char{17};
            file.write(damaged);
        }
        CHECK_THROWS_AS(open(), std::runtime_error);
    }
}

TEST_SUITE("determinism")
{
    TEST_CASE("Two replays give the same hash, on every book")
    {
        const auto          messages = generate(kSmallFlow);
        const std::uint64_t hash     = replayHash<ob::BaselineBook>(messages, kSmallFlow.book);
        CHECK(hash == replayHash<ob::BaselineBook>(messages, kSmallFlow.book));
        CHECK(hash == replayHash<ob::ReferenceBook>(messages, kSmallFlow.book));
        CHECK(hash == replayHash<ob::FastBook>(messages, kSmallFlow.book));

        // Known value: every compiler and platform must find it. It changes only if the generator, the matching rules
        // or the hash change on purpose.
        CHECK(hash == 0xa627774b6dfd9cd2ULL);
    }

    TEST_CASE("One different message changes the hash")
    {
        auto                messages = generate(kSmallFlow);
        const std::uint64_t hash     = replayHash<ob::BaselineBook>(messages, kSmallFlow.book);
        messages[250].qty += 1;
        CHECK(hash != replayHash<ob::BaselineBook>(messages, kSmallFlow.book));
    }
}
