#!/usr/bin/env bash
# Run the store comparison, the phase check and all controller tests, and count partial writes, underfill
# reads and RFOs for each. No root. About 5 minutes for each memory.
#   ./run.sh              HBM2e, then DDR5
#   ./run.sh ddr5         one memory
#   ./run.sh ddr5 1 9     only tests 1 and 9
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
if [ $# -gt 0 ]; then mems=$1; shift; else mems="hbm2e ddr5"; fi
build=$here/../../../build
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export WRAP=$here/count.sh
for mem in $mems; do
    case $mem in
        hbm2e) node=4 flags="" UNIT=uncore_hbm ;;
        ddr5)  node=0 flags="-DDDR5" UNIT=uncore_imc ;;
        *) echo "error: memory is hbm2e or ddr5" >&2; exit 2 ;;
    esac
    export UNIT
    g++ $flags -O2 -std=c++17 -Wall -pthread "$here/store-types/test.cpp" -o "$build/$mem-store-types"
    mkdir -p "$here/store-types/logs/$mem"
    (cd "$here/store-types/logs/$mem" && { uptime; date; numactl -m "$node" "$build/$mem-store-types"; } > log.txt 2>&1)
    g++ $flags -O2 -std=c++17 -Wall -pthread "$here/phases/test.cpp" -o "$build/$mem-phases"
    mkdir -p "$here/phases/logs/$mem"
    (cd "$here/phases/logs/$mem" && numactl -m "$node" "$build/$mem-phases" > log.txt 2>&1)
    # First pass: results, with counters that the tests do not use.
    PASS=writes MEM=$mem RESULTS=$here/$mem "$here/../hbm2e/common/run.sh" "$@"
    # Second pass: only the DRAM counters are kept.
    PASS=underfill MEM=$mem RESULTS=$tmp/$mem "$here/../hbm2e/common/run.sh" "$@" > /dev/null
    for d in "$tmp/$mem"/*/; do cp "$d"logs/counters-*-dram.csv "$here/$mem/$(basename "$d")/logs/"; done
done
"$here/summary.py"
PYTHONDONTWRITEBYTECODE=1 "$here/store-types/plot.py"
