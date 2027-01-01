#include "command_line.hpp"
#include "cycle_clock.hpp"
#include "latency_histogram.hpp"
#include "ob/book_baseline.hpp"
#include "ob/book_fast.hpp"
#include "ob/book_reference.hpp"
#include "ob/event_hash.hpp"
#include "ob/flow_file.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// Replays a flow file on a book: checks the answers with a hash, then measures throughput and latency.
namespace
{
    constexpr const char* kUsage = "usage: replay <flow file> [--book NAME] [--runs N] [--latency 0|1] [--csv FILE]\n"
                                   "  --book     fast, baseline or reference                   (default fast)\n"
                                   "  --runs     timed runs; 0 only computes the hash          (default 5)\n"
                                   "  --latency  0 skips the latency runs, to profile the book (default 1)\n"
                                   "  --csv      writes the latency histogram for plot_latency.py\n";

    // What to measure.
    struct Options
    {
        std::uint32_t runs        = 5;    // Timed runs of each kind.
        bool          withLatency = true; // Also times every message on its own.
        std::string   csvPath;            // Where to write the histogram, or empty.
    };

#pragma region Message classes

    // Messages are grouped by the work they ask for: a cancel and a market order have little in common.
    enum MessageClass : std::uint8_t
    {
        LimitAdd,
        Immediate,
        Cancel,
        Modify,
        ClassCount,
    };
    constexpr std::array<std::string_view, ClassCount> kClassNames{"limit", "market/ioc", "cancel", "modify"};

    MessageClass classOf(const ob::Message& message) noexcept
    {
        switch (message.type) {
        case ob::MessageType::Cancel:
            return Cancel;
        case ob::MessageType::Modify:
            return Modify;
        case ob::MessageType::Add:
            break;
        }
        return message.orderType == ob::OrderType::Limit ? LimitAdd : Immediate;
    }

    using Histograms = std::array<LatencyHistogram, ClassCount>;

#pragma endregion

#pragma region Passes

    // Book filled with the warm-up messages.
    template <typename Book>
    std::unique_ptr<Book> makeWarmBook(const ob::FlowReader& flow)
    {
        auto book = std::make_unique<Book>(flow.header().bookConfig());
        for (const ob::Message& message : flow.warmup())
            ob::apply(*book, message);
        return book;
    }

    // Replays everything and prints the hash of all the events and of the final book.
    template <typename Book>
    void printHash(const ob::FlowReader& flow)
    {
        Book                         book(flow.header().bookConfig());
        ob::EventHasher              hasher;
        std::array<std::uint64_t, 4> counts{};
        for (const ob::Message& message : flow.messages())
            for (const ob::Event& event : ob::apply(book, message)) {
                hasher.add(event);
                ++counts[static_cast<std::size_t>(event.type)];
            }
        hasher.addLevels(book, flow.header().bookConfig());

        std::cout << "events      ";
        for (std::size_t i = 0; i < counts.size(); ++i)
            std::cout << (i > 0 ? ", " : "") << counts[i] << ' ' << ob::eventTypeName(static_cast<ob::EventType>(i));
        std::cout << "\nfinal book  " << book.orderCount() << " resting orders\n"
                  << "hash        " << std::hex << std::setfill('0') << std::setw(16) << hasher.value() << std::dec
                  << std::setfill(' ') << '\n';
    }

    // Messages per second, without any clock reading between the messages.
    template <typename Book>
    double measureThroughput(const ob::FlowReader& flow)
    {
        const auto  book       = makeWarmBook<Book>(flow);
        std::size_t eventCount = 0;

        const auto begin = std::chrono::steady_clock::now();
        for (const ob::Message& message : flow.measured())
            eventCount += ob::apply(*book, message).size();
        const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - begin;

        // Using the result keeps the compiler from removing the work.
        if (eventCount == 0 && !flow.measured().empty())
            throw std::logic_error("a message must always produce an event");
        return static_cast<double>(flow.measured().size()) / elapsed.count();
    }

    // Time taken by each message, from the call to the return.
    template <typename Book>
    void measureLatency(const ob::FlowReader& flow, Histograms& histograms)
    {
        const auto book = makeWarmBook<Book>(flow);
        for (const ob::Message& stored : flow.measured()) {
            // Copied first: the time to fetch the message from the file is not the book's.
            const ob::Message   message = stored;
            const std::uint64_t begin   = CycleClock::start();
            const ob::Events    events  = ob::apply(*book, message);
            const std::uint64_t end     = CycleClock::stop();
            if (events.empty())
                throw std::logic_error("a message must always produce an event");
            histograms[classOf(message)].record(end - begin);
        }
    }

#pragma endregion

#pragma region Report

    void printRow(std::string_view name, const LatencyHistogram& histogram, double nanoseconds)
    {
        std::cout << std::left << std::setw(12) << name << std::right << std::setw(12) << histogram.count();
        for (const double percentage : {50.0, 90.0, 99.0, 99.9, 99.99})
            std::cout << std::setw(9) << static_cast<double>(histogram.percentile(percentage)) * nanoseconds;
        std::cout << std::setw(11) << static_cast<double>(histogram.max()) * nanoseconds << '\n';
    }

    void writeCsv(const std::string& path, const Histograms& histograms, double nanoseconds)
    {
        std::ofstream file(path);
        file << "class,nanoseconds,count\n";
        for (std::size_t i = 0; i < histograms.size(); ++i)
            histograms[i].forEachBucket([&](std::int64_t ticks, std::int64_t count) {
                file << kClassNames[i] << ',' << static_cast<double>(ticks) * nanoseconds << ',' << count << '\n';
            });
        if (!file)
            throw std::runtime_error("cannot write " + path);
    }

    template <typename Book>
    void replay(const ob::FlowReader& flow, const Options& options)
    {
        printHash<Book>(flow);
        if (options.runs == 0)
            return;

        // Runs of the two kinds alternate, so that a slow moment of the machine does not hit only one of them.
        std::vector<double> throughputs;
        Histograms          histograms;
        for (std::uint32_t i = 0; i < options.runs; ++i) {
            throughputs.push_back(measureThroughput<Book>(flow) / 1e6);
            if (options.withLatency)
                measureLatency<Book>(flow, histograms);
        }
        std::ranges::sort(throughputs);

        const double nanoseconds = CycleClock::nanosecondsPerTick();
        std::cout << std::fixed << std::setprecision(2) << "throughput  " << throughputs[throughputs.size() / 2]
                  << " M messages/s (median of " << options.runs << " runs, " << throughputs.front() << " to "
                  << throughputs.back() << ")\n";
        if (!options.withLatency)
            return;

        std::cout << std::setprecision(0)
                  << "\nlatency (ns)       count      p50      p90      p99    p99.9   p99.99        max\n";

        LatencyHistogram all;
        for (const LatencyHistogram& histogram : histograms)
            all.add(histogram);
        printRow("all", all, nanoseconds);
        for (std::size_t i = 0; i < histograms.size(); ++i)
            printRow(kClassNames[i], histograms[i], nanoseconds);
        std::cout << "\nThe clock itself accounts for about "
                  << static_cast<double>(CycleClock::overhead()) * nanoseconds << " ns of each latency.\n";

        if (!options.csvPath.empty())
            writeCsv(options.csvPath, histograms, nanoseconds);
    }

#pragma endregion

    int run(std::span<const char* const> arguments)
    {
        const CommandLine commandLine(arguments, {"book", "runs", "latency", "csv"});
        if (commandLine.positional().size() != 1) {
            std::cerr << kUsage;
            return 2;
        }

        const ob::FlowReader flow(commandLine.positional().front());
        const std::string    book = commandLine.text("book", "fast");
        const Options        options{.runs        = commandLine.number<std::uint32_t>("runs", 5),
                                     .withLatency = commandLine.number("latency", 1u) != 0,
                                     .csvPath     = commandLine.text("csv", "")};

        std::cout << "flow        " << flow.warmup().size() << " warm-up + " << flow.measured().size()
                  << " messages, seed " << flow.header().seed << "\nbook        " << book << '\n';
        if (book == "fast")
            replay<ob::FastBook>(flow, options);
        else if (book == "baseline")
            replay<ob::BaselineBook>(flow, options);
        else if (book == "reference")
            replay<ob::ReferenceBook>(flow, options);
        else
            throw std::invalid_argument("unknown book " + book);
        return 0;
    }
}

int main(int argc, char** argv)
{
    try {
        return run({argv, static_cast<std::size_t>(argc)});
    } catch (const std::exception& error) {
        std::cerr << "replay: " << error.what() << '\n';
        return 1;
    }
}
