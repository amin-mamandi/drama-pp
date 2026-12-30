#!/usr/bin/env python3
"""Plot CSV files of wpq_depth (needs matplotlib).

usage: wpq_depth_plot.py PREFIX NAME=DEPTH=FILE.csv ...

PREFIX-burst-time.pdf:  time per write for bursts of different sizes. Small bursts fit into the buffers
       in front of the bank. For large bursts, the core waits for the bank.
PREFIX-queue-level.pdf: share of time with at least N writes in the queue, while one bank is flooded.
DEPTH is the queue size to draw.
"""
import csv
import os
import sys

if len(sys.argv) < 3 or sys.argv[1].startswith("-"):
    sys.exit(__doc__)
from plotstyle import BLUE, LINE, ORANGE, legend, log_axis, mark, save, separate

burst, level = separate(2)
for color, arg in zip((BLUE, ORANGE), sys.argv[2:]):
    name, depth, path = arg.split("=", 2)
    with open(path) as f:
        data = [(r["test"], int(r["n"]), float(r["value"])) for r in csv.DictReader(f)]
    x = [(n, v / 1e3) for test, n, v in data if test == "burst_cycles"]
    burst.plot(*zip(*x), color=color, label=name, **LINE)
    x = [(n, 100 * v) for test, n, v in data if test != "burst_cycles" and n <= 72]
    level.plot(*zip(*x), color=color, label=name, **LINE)
    mark(level, f"limit: {depth}", x=int(depth), at=.5, color=color)
burst.set(xlabel="Writes sent in one burst (cache lines)", ylabel="Time to send the burst (1000 cycles)", ylim=(0, None), xlim=(0, None))
level.set(xlabel="Writes waiting in the queue, N (entries)", ylabel="Time with at least N writes (%)", ylim=(0, 104), xlim=(0, 72))
legend(burst, "Memory (one bank is written)")
legend(level, "Memory (one bank is written)")
for ax, name in ((burst, "burst-time"), (level, "queue-level")):
    save(ax, os.path.abspath(f"{sys.argv[1]}-{name}.pdf"))
