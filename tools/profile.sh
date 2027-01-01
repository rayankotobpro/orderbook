#!/usr/bin/env bash
# Shows where the replay spends its time and its cache misses (Linux perf, about 30 s).
# Usage: tools/profile.sh [book, default baseline] [number of functions, default 12]
# Needs the reference flow written by tools/measure.sh, and perf_event_paranoid <= 2:
#   echo 2 | sudo tee /proc/sys/kernel/perf_event_paranoid
set -euo pipefail
cd "$(dirname "$0")/.."
book="${1:-baseline}"
lines="${2:-12}"
core="${CORE:-3}"
out=build/measure
flow="$out/reference-10M.flow"
command=(taskset -c "$core" build/profile/replay "$flow" --book "$book" --runs 10 --latency 0)

cmake --preset profile > /dev/null
cmake --build --preset profile > /dev/null

# The kernel is left out: the book makes no system call once it is built.
echo "== Counters"
perf stat -e cycles:u,instructions:u,branch-misses:u,L1-dcache-load-misses:u,l2_rqsts.miss:u,LLC-load-misses:u \
    "${command[@]}" 2>&1 | grep -E 'cycles|instructions|misses|miss|throughput' || true
for event in cycles:u cache-misses:u; do
    perf record --quiet -e "$event" -o "$out/$book.perf" "${command[@]}" > /dev/null
    echo "== $event"
    perf report -i "$out/$book.perf" --stdio --no-children --percent-limit 0.8 -F overhead,symbol 2>/dev/null |
        grep -E '^ +[0-9]' | head -n "$lines" | cut -c1-150 || true
done
