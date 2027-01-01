#!/usr/bin/env bash
# Fails if a source file does not follow .clang-format. Usage: tools/check_format.sh [--fix]
set -euo pipefail
cd "$(dirname "$0")/.."
formatter="${CLANG_FORMAT:-clang-format}"
mode=(--dry-run -Werror)
if [[ "${1:-}" == "--fix" ]]; then mode=(-i); fi
find include src tests bench tools \( -name '*.hpp' -o -name '*.cpp' \) -print0 | xargs -0 "$formatter" "${mode[@]}"
echo "clang-format: done"
