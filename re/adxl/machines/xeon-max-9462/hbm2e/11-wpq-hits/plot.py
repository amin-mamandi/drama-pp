#!/usr/bin/env python3
"""DRAM commands per round for a line that is read, or written again, after a write."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, DDR5, LINE, ORANGE, legend, mark, rows, save, separate, shades

read, write = separate(2)
data = rows("hits.csv")
line, memory = (1, "DDR5") if DDR5 else (2, "HBM")     # commands for one line
for ax, case, key, label, base, note, colors in (
        (read, "write, read it", "read_commands", f"Read commands sent to {memory}", line, f"one full line = {line}", shades(BLUE, 3)),
        (write, "write, write it again", "write_commands", f"Write commands sent to {memory}", 2 * line, f"two full lines = {2 * line}", shades(ORANGE, 3))):
    for color, n in zip(colors, (0, 4, 11)):
        x = [r for r in data if r["readers"] == n and r["case"] == case]
        ax.plot([r["delay_us"] for r in x], [r[key] for r in x], color=color, label=f"{n} readers", **LINE)
    second = "read" if ax is read else "second write"
    ax.set(xlabel=f"Time from the write to the {second} (µs)", ylabel=label, ylim=(0, base * 1.15), xlim=(0, 10.4))
    mark(ax, note, y=base, at=.98, ha="right")
    legend(ax, "Load on the other banks", 3)
save(read, "read-after-write.pdf")
save(write, "write-after-write.pdf")
