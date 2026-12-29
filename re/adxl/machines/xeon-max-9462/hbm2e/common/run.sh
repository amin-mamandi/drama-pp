#!/usr/bin/env bash
# Build and run the controller tests, then plot. No root needed.
#   common/run.sh            all tests
#   common/run.sh 3 6        only tests 3 and 6
# Results are written into each test directory (they replace the old ones).
#   OUT=run2 common/run.sh   write to a subdirectory of each test instead, no plots
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
[ $# -gt 0 ] || set -- 1 2 3 4 5 6 7 8 9
mkdir -p ../../../build
for n in "$@"; do
    d=$(ls -d "$n"-*/)
    echo "=== $d"
    bin=$(cd ../../../build && pwd)/hbm-test-$n
    g++ -O2 -std=c++17 -Wall -pthread "$d/test.cpp" -o "$bin"
    mkdir -p "$d/${OUT:-.}"
    (cd "$d/${OUT:-.}" && { uptime; date; numactl -m 4 "$bin"; } > log.txt 2>&1) || { tail -n 3 "$d/${OUT:-.}/log.txt"; exit 1; }
    if [ -z "${OUT:-}" ] && [ -f "$d/plot.py" ]; then (cd "$d" && PYTHONDONTWRITEBYTECODE=1 python3 plot.py); fi
done
