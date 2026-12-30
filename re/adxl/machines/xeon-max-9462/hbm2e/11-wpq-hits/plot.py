#!/usr/bin/env python3
"""DRAM commands per round for a line that is read, or written again, after a write."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, LINE, ORANGE, legend, mark, rows, save, separate, shades

read, write = separate(2)
data = rows("hits.csv")
for ax, case, key, label, base, note, colors in (
        (read, "write, read it", "read_commands", "Read commands sent to HBM", 2, "one full line = 2", shades(BLUE, 3)),
        (write, "write, write it again", "write_commands", "Write commands sent to HBM", 4, "two full lines = 4", shades(ORANGE, 3))):
    for color, n in zip(colors, (0, 4, 11)):
        x = [r for r in data if r["readers"] == n and r["case"] == case]
        ax.plot([r["delay_us"] for r in x], [r[key] for r in x], color=color, label=f"{n} readers", **LINE)
    second = "read" if ax is read else "second write"
    ax.set(xlabel=f"Time from the write to the {second} (µs)", ylabel=label, ylim=(0, base * 1.15), xlim=(0, 10.4))
    mark(ax, note, y=base, at=.98, ha="right")
    legend(ax, "Load on the other banks", 3)
save(read, "read-after-write.pdf")
save(write, "write-after-write.pdf")
