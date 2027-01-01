# Benchmarks

Reproduce with (Linux):

```bash
cmake --preset release && cmake --build --preset release
tools/measure.sh baseline   # about 30 s
tools/measure.sh fast
```

Both books replay the same synthetic flow of 10 million messages: 49 % limit orders, 45 % cancels, 6 % modifies, market
and IOC orders. Throughput is the median of 5 runs. Latency is the time to process one message, without queueing, and
includes about 9 ns for the clock. Operations alone are measured with Google Benchmark on 10 000 resting orders.

Machine: Intel Core i7-10750H, Linux, GCC 15.2, `-O3`, program pinned to one core, CPU governor `performance`.

## Overall

The baseline uses `std::map`, `std::list` and `std::unordered_map`. Both books give exactly the same answers.

| | Baseline | Optimized | Gain |
| --- | ---: | ---: | ---: |
| Throughput (million messages/s) | 12.4 | 41.9 | **×3.4** |
| Latency p50 (ns) | 87 | 37 | **÷2.4** |
| Latency p99 (ns) | 225 | 72 | **÷3.1** |
| Latency p99.9 (ns) | 346 | 168 | **÷2.1** |

## Each operation alone

| Operation | Baseline (ns) | Optimized (ns) | Gain |
| --- | ---: | ---: | ---: |
| Add an order | 83.6 | 15.7 | **÷5.3** |
| Cancel an order | 70.7 | 14.2 | **÷5.0** |
| Lower a quantity | 22.3 | 8.5 | **÷2.6** |
| Match one order | 66.0 | 19.0 | **÷3.5** |
| Read the best prices | 15.0 | 2.7 | **÷5.6** |

## Gain of each optimization

Each step includes the previous ones.

| Step | Million messages/s | p99.9 (ns) | Why |
| --- | ---: | ---: | --- |
| Baseline | 12.1 | 355 | |
| Preallocated memory pool | 15.0 | 270 | Recycled orders are still in the cache |
| Orders linked to each other in one array | 14.8 | 244 | No gain alone, but makes the next step possible |
| Price levels in a flat array | 20.9 | 215 | The price gives the address: no tree to search |
| One bit per price to find the next best one | 21.0 | 214 | Sparse books: 71 ns instead of 3 329 ns, 10 000 ticks away |
| Custom hash table for order ids | 39.6 | 424 | One memory read instead of a chain of pointers |
| Events written field by field | 41.6 | 435 | Avoids a stall when the processor copies the event |
| Hash table entries of 8 bytes instead of 16 | 43.5 | 176 | Half the memory: the table fits better in the cache |

The total gain is higher than in the first table because today's baseline also benefits from the event optimization.
