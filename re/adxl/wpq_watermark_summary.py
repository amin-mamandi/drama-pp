#!/usr/bin/env python3
"""Estimate the write drain behavior from the CSV file of wpq_watermark.

usage: wpq_watermark_summary.py FILE.csv

One line per load:
  period  time between rises through level 8, in us. At low write rates this is
          the time between two drains.
  top     highest level in use for at least 1% of the time.
  low     estimated level where level-triggered drains stop: the rises per 1000
          writes, above their value at levels 24-32, reach half of their plateau
          at levels 50-55. Printed only if the queue often reaches level 58.
  spike   level 57-60 with the most rises, for the same loads.

The windows 24-32, 50-55 and 57-60 are chosen for a 64-entry queue.
"""
import csv
import statistics
import sys

if len(sys.argv) != 2 or sys.argv[1].startswith("-"):
    sys.exit(__doc__)

loads = {}
with open(sys.argv[1]) as f:
    for row in csv.DictReader(f):
        key = int(row["readers"]), int(row["gap_cycles"]), float(row["write_gbps"])
        loads.setdefault(key, {})[int(row["level"])] = (
            float(row["share_of_cycles"]), float(row["rises_per_1000_writes"]))

print("readers  gap  write GB/s  period us  top  low  spike")
for (readers, gap, gbps), levels in loads.items():
    share = {n: v[0] for n, v in levels.items()}
    rises = {n: v[1] for n, v in levels.items()}
    writes_per_us = gbps * 1e3 / 64
    period = f"{1e3 / (rises[8] * writes_per_us):.1f}" if rises[8] > 1 else "-"
    top = max((n for n in share if share[n] >= 0.01), default=0)
    low = spike = "-"
    if share[58] >= 0.10:
        base = statistics.median(rises[n] for n in range(24, 33))
        plateau = statistics.median(rises[n] for n in range(50, 56))
        half = (base + plateau) / 2
        low = next((n for n in range(33, 56) if rises[n] >= half), "-")
        spike = max(range(57, 61), key=rises.get)
    print(f"{readers:7} {gap:4} {gbps:11.2f} {period:>10} {top:4} {low:>4} {spike:>6}")
