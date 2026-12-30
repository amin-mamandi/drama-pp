#!/usr/bin/env bash
# Find the CHA of every address and the place of every CHA. About 30 seconds.
#   ./run.sh             all, no root (needs perf_event_paranoid <= 0 and free 2 MiB pages on all nodes)
#   sudo ./run.sh hash   only the address function, now with the address bits above 20
#   OUT=run2 ./run.sh    write to run2/
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
mkdir -p ../../../build "${OUT:-.}"
bin=$(cd ../../../build && pwd)/cha_map
g++ -O2 -std=c++17 -Wall -pthread -mcldemote cha_map.cpp -o "$bin"
here=$PWD
cd "${OUT:-.}"
{ date; for part in ${1:-hash routes latency}; do "$bin" "$part"; done; echo; python3 "$here/solve.py"; } 2>&1 | tee log.txt
[ "${1:-}" = hash ] || [ -n "${OUT:-}" ] || PYTHONDONTWRITEBYTECODE=1 python3 "$here/plot.py"
