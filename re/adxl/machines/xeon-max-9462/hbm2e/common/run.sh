#!/usr/bin/env bash
# Build and run the controller tests, then plot. No root needed.
#   common/run.sh            all tests, on HBM2e
#   common/run.sh 3 6        only tests 3 and 6
# Data goes to <test>/logs/ (it replaces the old data), the plots to <test>/*.pdf.
#   OUT=run2 common/run.sh   write the data to <test>/logs/run2/ instead, no plots
#   MEM=ddr5 common/run.sh   the same tests on DDR5; results go to ../ddr5/<test>/
#   RESULTS=DIR common/run.sh   write to DIR/<test>/ instead
#   WRAP=PROGRAM common/run.sh  start each test through PROGRAM (see ../full-line-writes)
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
if [ $# -eq 0 ]; then
    set -- 1 2 3 4 5 6 7 8 9 10 11 12 13
    [ "${MEM:-hbm2e}" = ddr5 ] || set -- "$@" 14 15 16 17 18    # checked on HBM2e only
fi
case ${MEM:-hbm2e} in
    hbm2e) node=4 flags="" ;;
    ddr5)  node=0 flags="-DDDR5" ;;
    *) echo "error: MEM is hbm2e or ddr5" >&2; exit 2 ;;
esac
results=${RESULTS:-$(cd "../${MEM:-hbm2e}" && pwd)}
mkdir -p "$results"
results=$(cd "$results" && pwd)
export PYTHONDONTWRITEBYTECODE=1
mkdir -p ../../../build
for n in "$@"; do
    d=$(ls -d "$n"-*/); d=${d%/}
    echo "=== ${MEM:-hbm2e} $d"
    bin=$(cd ../../../build && pwd)/${MEM:-hbm}-test-$n
    out=$results/$d/logs/${OUT:-.}
    g++ $flags -O2 -std=c++17 -Wall -pthread "$d/test.cpp" -o "$bin"
    mkdir -p "$out"
    (cd "$out" && { uptime; date; ${WRAP:-} numactl -m "$node" "$bin"; } > log.txt 2>&1) || { tail -n 3 "$out/log.txt"; exit 1; }
    for extra in policy adapt; do                      # more tests of test 3
        [ -f "$d/$extra.cpp" ] || continue
        g++ $flags -O2 -std=c++17 -Wall -pthread "$d/$extra.cpp" -o "$bin-$extra"
        # They need pseudo-channel 0, which depends on the memory we get: try again if needed.
        for try in 1 2 3 4 5 6; do
            (cd "$out" && ${WRAP:-} numactl -m "$node" "$bin-$extra" > $extra.txt 2>&1) && break
            [ "$try" -lt 6 ] || { tail -n 3 "$out/$extra.txt"; exit 1; }
        done
    done
    [ -n "${OUT:-}" ] || python3 "$d/plot.py" "$results/$d"
done
