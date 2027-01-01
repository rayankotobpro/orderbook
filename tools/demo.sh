#!/usr/bin/env bash
# Terminal session shown in the README: types real commands and lets them run. Recorded by tools/make_demo.sh.
set -euo pipefail
cd "$(dirname "$0")/../build/release"
flow="$(mktemp -d)/demo.flow"
trap 'rm -r "$(dirname "$flow")"' EXIT

# Prints a comment line.
say() {
    printf '\e[38;5;244m# %s\e[0m\n' "$1"
    sleep 0.7
}

# Types a command letter by letter, then runs it with the real path of the flow.
run() {
    printf '\e[1;32m$\e[0m '
    for ((i = 0; i < ${#1}; i++)); do
        printf '%s' "${1:i:1}"
        sleep 0.025
    done
    sleep 0.3
    printf '\n'
    eval "${1//demo.flow/$flow}" | sed "s|$flow|demo.flow|"
    sleep "$2"
    printf '\n'
}

say 'Write one million random orders to a file: same seed, same bytes'
run './gen_flow demo.flow --messages 1000000 --seed 1' 1
say 'Replay them on the book written with std::map, std::list and std::unordered_map'
run './replay demo.flow --book baseline --latency 0' 2.2
say 'Same orders on the optimized book: same hash, so exactly the same answers'
run './replay demo.flow --book fast --latency 0' 2.5
say 'Latency of every message, by kind'
run './replay demo.flow | tail -n 8 | head -n 6' 4
