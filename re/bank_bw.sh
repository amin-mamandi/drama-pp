#!/bin/bash
# One bank alone, then two threads: same bank, partner across bit 23 (23^33 = BA1),
# and partner across one other bit (default 32: 22^32 = BA0, the other bank bit).
#
# Usage: sudo ./bank_bw.sh [map512.txt|map256.txt] [bank=0] [read|write|ntwrite] [other_bit=32]
# Build: g++ -O2 -std=c++11 -pthread bank_bw.cpp -o bank_bw
set -e
cd "$(dirname "$0")"
MAP=${1:-map512.txt}; BANK=${2:-0}; OP=${3:-read}; OTHER=${4:-32}
[ "$(id -u)" = 0 ] || { echo "run with sudo (needs physical addresses)"; exit 1; }
[ -x ./bank_bw ] || { echo "build first: g++ -O2 -std=c++11 -pthread bank_bw.cpp -o bank_bw"; exit 1; }

run() { echo "== $1"; shift; numactl -N 2 -m 2 ./bank_bw -m "$MAP" -a "$BANK" -o "$OP" "$@" | tail -n +2; echo; }

echo "$MAP, bank $BANK, $OP"; echo
run "1 thread"
run "2 threads, same bank            (one bank: each ~1/2)" -s
run "2 threads, bit 23 partner (BA1) (folded: each ~1/2, independent: each ~1x)" -x 23
run "2 threads, bit $OTHER partner          (independent: each ~1x)" -x "$OTHER"
