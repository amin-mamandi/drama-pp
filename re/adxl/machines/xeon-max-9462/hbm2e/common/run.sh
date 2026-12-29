#!/usr/bin/env bash
# Build and run the controller tests, then plot. No root needed.
#   common/run.sh            all tests, on HBM2e
#   common/run.sh 3 6        only tests 3 and 6
# Results are written into each test directory (they replace the old ones).
#   OUT=run2 common/run.sh   write to a subdirectory of each test instead, no plots
#   MEM=ddr5 common/run.sh   the same tests on DDR5; results go to ../ddr5/<test>/
#   RESULTS=DIR common/run.sh   write to DIR/<test>/ instead
#   WRAP=PROGRAM common/run.sh  start each test through PROGRAM (see ../full-line-writes)
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
if [ $# -eq 0 ]; then
    set -- 1 2 3 4 5 6 7 8 9
    [ "${MEM:-hbm2e}" = ddr5 ] || set -- "$@" 10    # test 10 has been checked on HBM2e only
fi
case ${MEM:-hbm2e} in
    hbm2e) node=4 flags="" ;;
    ddr5)  node=0 flags="-DDDR5" ;;
    *) echo "error: MEM is hbm2e or ddr5" >&2; exit 2 ;;
esac
results=${RESULTS:-$(cd "../${MEM:-hbm2e}" && pwd)}
mkdir -p "$results"
results=$(cd "$results" && pwd)
export PYTHONPATH=$PWD/common PYTHONDONTWRITEBYTECODE=1
mkdir -p ../../../build
for n in "$@"; do
    d=$(ls -d "$n"-*/); d=${d%/}
    echo "=== ${MEM:-hbm2e} $d"
    bin=$(cd ../../../build && pwd)/${MEM:-hbm}-test-$n
    out=$results/$d/${OUT:-.}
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
    if [ -z "${OUT:-}" ] && [ -f "$d/plot.py" ]; then (cd "$results/$d" && python3 "$OLDPWD/$d/plot.py"); fi
done
