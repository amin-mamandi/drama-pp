#!/bin/bash
# The BA1 test (map512.txt): the bandwidth of one bank while nothing else runs, then while
# a second bank_bw uses the same bank, the BA1 partner (bank ^ 2) or the BA0 partner (bank ^ 1).
#
# Usage: sudo ./bank_bw.sh [bank=0] [read|write|ntwrite]
# Build: g++ -O2 -std=c++11 bank_bw.cpp -o bank_bw
set -e
cd "$(dirname "$0")"
BANK=$((${1:-0})); OP=${2:-read}; OTHER=
[ "$(id -u)" = 0 ] || { echo "run with sudo (needs physical addresses)"; exit 1; }
[ -x ./bank_bw ] || { echo "build first: g++ -O2 -std=c++11 bank_bw.cpp -o bank_bw"; exit 1; }
trap '[ -z "$OTHER" ] || kill "$OTHER" 2>/dev/null || true' EXIT

bw() { exec numactl -N 2 -m 2 ./bank_bw -m map512.txt -o "$OP" "$@"; }
run() { # label [bank of the second bank_bw]
    if [ -n "$2" ]; then
        coproc bw -b "$2"
        OTHER=$COPROC_PID
        for _ in 1 2; do read -r _ <&"${COPROC[0]}" || { echo "second bank_bw failed"; exit 1; }; done # it is measuring now
    fi
    printf '%-42s' "$1"; (bw -b "$BANK" -p 10000) | tail -n 1
    if [ -n "$OTHER" ]; then kill "$OTHER"; wait "$OTHER" || true; OTHER=; fi
}

run "alone"
run "other on the same bank" "$BANK"
run "other on the BA1 partner" "$((BANK ^ 2))"
run "other on the BA0 partner (independent)" "$((BANK ^ 1))"
