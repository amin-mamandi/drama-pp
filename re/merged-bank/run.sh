#!/bin/bash
# Vanilla vs patched measure on NUMA node 2. Everything (logs with all histograms,
# set files, maps) goes to merged-bank/runs/{256-vanilla,512-patched}/,
# replacing the previous run.
#
#   vanilla: -s 256  (vanilla refuses to write a map with -s 512 when it finds 256)
#   patched: -s 512  (finds 256 groups, then searches for the merged bank function)
#
# Usage: sudo ./merged-bank/run.sh
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
[ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
out="$here/runs"
common=(-t 60 -c 16 -g 160 -k 50 -i 10 -j 5 -r 5 -v 4)

run() { # name binary banks
    mkdir -p "$out/$1"
    rm -f "$out/$1"/set[0-9]*.txt "$out/$1"/{map.txt,full.log,command.txt}
    echo "numactl -N 2 -m 2 $here/$2 ${common[*]} -s $3 -f map.txt" > "$out/$1/command.txt"
    echo "== $1: $2 -s $3"
    (cd "$out/$1" && numactl -N 2 -m 2 "$here/$2" "${common[@]}" -s "$3" -f map.txt > full.log 2>&1) ||
        echo "   exit status $?"
    grep -E "Merged bank function|No merged|not the .* banks|Did not find|saved to|Timing breakdown" "$out/$1/full.log"
    echo
}

run 256-vanilla measure-vanilla 256
run 512-patched measure-patched 512
[ -n "${SUDO_USER:-}" ] && chown -R "$SUDO_USER": "$here/runs"
echo "Results: $out"
echo "  diff $out/256-vanilla/map.txt $out/512-patched/map.txt"
