#include "command_line.hpp"
#include "ob/flow_file.hpp"
#include "ob/flow_generator.hpp"

#include <cstdint>
#include <exception>
#include <iostream>
#include <span>

// Writes a synthetic order flow to a file. The same options always give the same bytes.
namespace
{
    constexpr const char* kUsage = "usage: gen_flow <output file> [--messages N] [--seed N] [--resting N]\n"
                                   "  --messages  messages after the warm-up       (default 1000000)\n"
                                   "  --seed      seed of the random generator     (default 1)\n"
                                   "  --resting   orders kept in the book, roughly (default 10000)\n";

    int run(std::span<const char* const> arguments)
    {
        const CommandLine commandLine(arguments, {"messages", "seed", "resting"});
        if (commandLine.positional().size() != 1) {
            std::cerr << kUsage;
            return 2;
        }

        ob::FlowConfig config;
        config.messageCount  = commandLine.number("messages", config.messageCount);
        config.seed          = commandLine.number("seed", config.seed);
        config.restingOrders = commandLine.number("resting", config.restingOrders);

        ob::FlowGenerator    generator(config);
        const ob::FlowHeader header = generator.header();
        ob::FlowWriter       writer(commandLine.positional().front(), header);
        for (std::uint64_t i = 0; i < header.messageCount; ++i)
            writer.write(generator.next());
        writer.finish();

        std::cout << "wrote " << header.messageCount << " messages (" << header.warmupCount << " of warm-up, seed "
                  << header.seed << ") to " << commandLine.positional().front() << '\n';
        return 0;
    }
}

int main(int argc, char** argv)
{
    try {
        return run({argv, static_cast<std::size_t>(argc)});
    } catch (const std::exception& error) {
        std::cerr << "gen_flow: " << error.what() << '\n';
        return 1;
    }
}
