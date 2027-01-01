#!/usr/bin/env bash
# Runs clang-tidy (profile in .clang-tidy) on the project's own sources and fails on any finding.
# Needs a configured build tree for compile_commands.json. Usage: tools/run_clang_tidy.sh [build dir, default build/debug]
# JOBS limits the number of parallel processes.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${1:-$root/build/debug}"
runner="${RUN_CLANG_TIDY:-run-clang-tidy}"
"$runner" -p "$build" -quiet -j "${JOBS:-$(nproc)}" "$root/(src|bench|tools)/.*\.cpp$"
echo "clang-tidy: no findings"
