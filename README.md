# orderbook

[![CI](../../actions/workflows/ci.yml/badge.svg)](../../actions/workflows/ci.yml)

**A limit order book and its matching engine in C++20: 41.9 million messages per second on one laptop core, 99 % of them
in less than 72 ns.**

![The same million orders replayed on both books, with the same hash](docs/demo.gif)

## Features

- **Matching:** limit, market and IOC orders, cancel and modify, with price-time priority.
- **Speed:** flat array of price levels, bit set to find the best price, custom hash table for order ids.
- **Memory:** no allocation once the book is built.
- **Determinism:** the same flow of orders always gives the same answers, checked with a hash.
- **Three books, one interface:** a simple one as reference, one with standard containers and the optimized one.
- **Tools:** random flow generator, and replay with throughput and latency percentiles.

## Run

Download the [latest release](../../releases/latest) for Linux or Windows, or [build it](#build) (the executables are
then in `build/release`). Open a terminal in that folder (PowerShell on Windows), then write a flow of one million
orders and replay it:

```bash
./gen_flow demo.flow --messages 1000000 --seed 1   # write a random flow
./replay demo.flow                                 # replay it on the optimized book
./replay demo.flow --book baseline                 # replay it on the standard containers
```

`replay` prints a hash of every answer, the throughput and the latency percentiles. Both books must print the same hash.

## Build

Requires CMake 3.25, Ninja and a C++20 compiler (GCC 14, Clang 18 or MSVC 2022). Other libraries are downloaded by CMake.

```bash
# Ubuntu only
sudo apt install build-essential cmake ninja-build

cmake --preset release
cmake --build --preset release
ctest --preset release
```

On Windows, run these commands from an *x64 Native Tools Command Prompt*, or open the folder in Visual Studio 2022.

## Benchmarks

On a synthetic flow of 10 million messages, against a book written with `std::map`, `std::list` and
`std::unordered_map`:

| | Standard containers | Optimized | Gain |
| --- | ---: | ---: | ---: |
| Throughput (million messages/s) | 12.4 | 41.9 | ×3.4 |
| Latency p50 (ns) | 87 | 37 | ÷2.4 |
| Latency p99 (ns) | 225 | 72 | ÷3.1 |
| Latency p99.9 (ns) | 346 | 168 | ÷2.1 |

Details and method: [BENCHMARKS.md](docs/BENCHMARKS.md).

## License

[MIT](LICENSE)
