orderbook - limit order book and matching engine
================================================

  gen_flow   writes a random flow of orders to a file
  replay     replays a flow on a book and prints a hash of every answer, the throughput and the latency

Requirements: a 64-bit x86 CPU. Linux build: glibc 2.39 or newer (Ubuntu 24.04, Fedora 40).

Run
---
Open a terminal in this folder. On Windows: right-click in the folder, then "Open in Terminal" (PowerShell).

  ./gen_flow demo.flow --messages 1000000 --seed 1
  ./replay demo.flow                      optimized book
  ./replay demo.flow --book baseline      book written with the standard containers

Both books must print the same hash. For steadier timings, close other programs and plug in the laptop.

Options
-------
  gen_flow <file>   --messages N   messages after the warm-up (default 1000000)
                    --seed N       seed of the random generator (default 1)
                    --resting N    orders kept in the book, roughly (default 10000)

  replay <file>     --book NAME    fast, baseline or reference (default fast)
                    --runs N       timed runs (default 5)
                    --latency 0    skips the latency runs
                    --csv FILE     writes the latency histogram

Source code and benchmarks: https://github.com/rayankotobpro/orderbook
The licenses are in the licenses folder.
