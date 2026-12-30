#!/usr/bin/env bash
#
# Repeat the HBM2e tests on one HBM node of the Xeon Max 9462.
#
#   ./run.sh [-n NODE] [-o DIR] [bios] [bandwidth] [wpq] [watermark]
#
#   bios       BIOS answers, map and map check      (sudo, loads adxl_xlate)
#   bandwidth  bandwidth of 256 bank pairs          (sudo)
#   wpq        depth of the write pending queue     (no root)
#   watermark  when the queue starts and stops draining (no root, uses 15 CPUs)
#
# With no test named, all four run. The default node is 4. Results go to a new
# directory, logs/<date-time>-node<N>/, so the reference results are kept.
# Run on an idle machine.

set -euo pipefail
export PYTHONDONTWRITEBYTECODE=1

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
adxl=$(cd "$here/../../.." && pwd)
node=4
out=""

while getopts "n:o:h" opt; do
    case $opt in
        n) node=$OPTARG ;;
        o) out=$OPTARG ;;
        h) sed -n '3,14s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) exit 2 ;;
    esac
done
shift $((OPTIND - 1))
[ $# -gt 0 ] || set -- bios bandwidth wpq watermark

case $node in
    4|5|6|7) ;;
    *) echo "error: HBM nodes are 4 to 7" >&2; exit 2 ;;
esac
for test in "$@"; do
    case $test in
        bios|bandwidth|wpq|watermark) ;;
        *) echo "error: unknown test: $test" >&2; exit 2 ;;
    esac
done

# The nearest CPUs: node 4 -> node 0, 5 -> 1, 6 -> 2, 7 -> 3 (8 cores each).
cpu_node=$((node - 4))
cpu=$((cpu_node * 8 + 4))

[ -n "$out" ] || out="$here/logs/$(date +%Y-%m-%d-%H%M%S)-node$node"
mkdir -p "$out"
out=$(cd "$out" && pwd)
echo "Node $node, CPU $cpu, results in $out"
uptime | tee "$out/uptime.txt"

run_bios() {
    local loaded=0
    if [ ! -e /proc/adxl_xlate ]; then
        make -C "$adxl" load
        loaded=1
    fi
    sudo "$adxl/adxl_check.py" -N "$node" -s "$out/bios-answers.csv.gz" -w "$out/map-bios.txt" \
        -m "$here/logs/map-bios.txt" -m "$here/logs/map-timing.txt" | tee "$out/bios-check.txt" || true
    if [ "$loaded" -eq 1 ]; then make -C "$adxl" unload; fi
}

run_bandwidth() {
    make -C "$adxl" pair_bw
    sudo numactl -N "$cpu_node" -m "$node" "$adxl/build/pair_bw" -P "$here/logs/map-bios.txt" \
        -x 17 -C 12,18 -R 21 -g 7 -c "$cpu" -o "$out/pair-bandwidth.csv" | tee "$out/pair-bandwidth.txt"
}

run_wpq() {
    make -C "$adxl" wpq_depth
    numactl -N "$cpu_node" -m "$node" "$adxl/build/wpq_depth" -u uncore_hbm -F 8,9,10 \
        -c "$cpu" -o "$out/wpq-depth.csv" | tee "$out/wpq-depth.txt"
    "$adxl/wpq_depth_plot.py" "$out/wpq-depth" "HBM2e=64=$out/wpq-depth.csv"
}

run_watermark() {
    # The writer comes first. Its hyperthread (b+32) comes last, so it idles longest.
    local b=$((cpu_node * 8)) cpus o
    cpus=$((b + 1))
    for o in 2 3 5 6 7 0 4 34 35 36 37 38 39 33; do cpus+=",$((b + o))"; done
    make -C "$adxl" wpq_watermark
    numactl -N "$cpu_node" -m "$node" "$adxl/build/wpq_watermark" -u uncore_hbm -F 8,9,10 \
        -B 12,8+14,9+15,17,18 -c "$cpus" -R 8,14 -G 500,250,190,180,160,120,100,85 -t 5 \
        -o "$out/wpq-watermark.csv" > "$out/wpq-watermark.txt"
    "$adxl/wpq_watermark_summary.py" "$out/wpq-watermark.csv" | tee "$out/wpq-watermark-summary.txt"
    "$adxl/wpq_watermark_plot.py" "$out/wpq-watermark.csv" "$out/wpq-watermark"
}

for test in "$@"; do
    echo
    echo "=== $test ==="
    "run_$test"
done
echo
echo "Done: $out"
