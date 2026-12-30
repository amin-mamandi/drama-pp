#!/usr/bin/env python3
"""What each way to write a line costs: extra DRAM traffic, ownership requests, and speed."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import AMBER, BAR, BLUE, ORANGE, PURPLE, legend, rows, save, separate

data = rows("hbm2e/store-types.csv")
names = ["1 x 64 B\nstream", "2 x 32 B\nstream", "8 x 8 B\nstream", "1 x 8 B\nstream", "8 B store\n+ flush", "64 B store\n+ flush"]
(cost,), (speed,) = separate(), separate()
kinds = ((BLUE, "normal_reads_per_line", "normal reads"), (PURPLE, "underfill_reads_per_line", "underfill reads"),
         (ORANGE, "partial_writes_per_line", "partial writes"), (AMBER, "rfo_per_line", "ownership requests (RFO)"))
for k, (color, key, name) in enumerate(kinds):
    cost.bar([i + (k - 1.5) * .21 for i in range(len(data))], [r[key] for r in data], .21, color=color, label=name, **BAR)
cost.set(ylabel="Extra operations per line written", ylim=(0, 1.1))
legend(cost, "Extra operation")
speed.bar(range(len(data)), [r["million_lines_per_s"] * .064 for r in data], .62, color=BLUE, **BAR)
for i, r in enumerate(data):
    speed.text(i, r["million_lines_per_s"] * .064 + .15, f"{r['million_lines_per_s'] * .064:.1f}", ha="center", va="bottom", fontsize=6.5)
speed.set(ylabel="Data written, one thread (GB/s)", ylim=(0, 12.5))
for ax in (cost, speed):
    ax.set_xticks(range(len(data)), names, fontsize=5.8)
    ax.set_xlabel("How the program writes one 64-byte line")
    ax.grid(False, axis="x")
save(cost, "extra-operations.pdf")
save(speed, "write-speed.pdf")
