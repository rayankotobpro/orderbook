#!/usr/bin/env bash
# Records tools/demo.sh and renders it as docs/demo.gif.
# Needs the release build, asciinema 3 (https://asciinema.org) and agg (https://github.com/asciinema/agg).
set -euo pipefail
cd "$(dirname "$0")/.."
recording="$(mktemp --suffix=.cast)"
trap 'rm "$recording"' EXIT

asciinema rec --quiet --overwrite --headless --window-size 96x32 --command tools/demo.sh "$recording"
agg --quiet --theme github-dark --font-family 'DejaVu Sans Mono' --font-size 15 --fps-cap 15 --last-frame-duration 4 \
    "$recording" docs/demo.gif
echo "docs/demo.gif: $(du -k docs/demo.gif | cut -f1) KB"
