#!/usr/bin/env bash
# Runs the reference measurement of docs/BENCHMARKS.md, always in the same conditions (Linux, about 30 s).
# Usage: tools/measure.sh [book: fast (default), baseline or reference] [output directory, default build/measure]
# CORE selects the processor the measured programs are pinned to (default 3).
set -euo pipefail
cd "$(dirname "$0")/.."
book="${1:-fast}"
out="${2:-build/measure}"
core="${CORE:-3}"
bin=build/release
mkdir -p "$out"

governor="$(cat "/sys/devices/system/cpu/cpu$core/cpufreq/scaling_governor" 2>/dev/null || echo unknown)"
if [[ "$governor" != performance ]]; then
    echo "warning: the CPU governor is '$governor', latencies will be unreliable. To fix it:" >&2
    echo "  echo performance | sudo tee /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor" >&2
fi
busy="$(LC_ALL=C top -b -n 2 -d 1 | awk '/^ *PID/ {pass++; next} pass == 2 && $9 > 10 && $12 != "top" {print "  " $12 " (" $9 " % of a core)"}')"
if [[ -n "$busy" ]]; then
    printf 'warning: these programs use the CPU and may disturb the measurement:\n%s\n' "$busy" >&2
fi

flow="$out/reference-10M.flow"
[[ -f "$flow" ]] || "$bin/gen_flow" "$flow" --messages 10000000 --seed 1
taskset -c "$core" "$bin/replay" "$flow" --book "$book" --runs 5 --csv "$out/$book.csv" | tee "$out/$book.txt"
echo
taskset -c "$core" "$bin/ob_bench" --benchmark_filter="${book^}Book|Clock" --benchmark_min_time=0.3s 2>/dev/null | tee "$out/$book-operations.txt"
