#!/usr/bin/env python3
"""How long a row stays open: latency of a second read, and activations per read."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, DDR5, GREEN, LINE, PURPLE, RED, legend, log_axis, mark, panels, rows, save, separate, shades

data = rows("latency.csv")
fig, (idle, busy) = panels(2, sharey=True)       # side by side: the same axes
adapt, = separate()
top = max(r["median_ns"] for r in data if r["background_readers"] in (0, 6) and r["delay_ns"] <= 200)
for ax, n, title in ((idle, 0, "Idle channel"), (busy, 6, "6 readers on other banks")):
    for color, key, name in ((BLUE, "same_row", "same row"), (RED, "other_row", "other row, same bank"), (GREEN, "other_bank", "other bank")):
        x = [r for r in data if r["pair"] == key and r["background_readers"] == n and r["delay_ns"] <= 200]
        ax.plot([r["delay_ns"] for r in x], [r["median_ns"] for r in x], color=color, label=name, **LINE)
    ax.set(xlabel="Delay after the first read (ns)", ylim=(100, 1.04 * top))
    ax.text(.5, .97, title, transform=ax.transAxes, ha="center", va="top", fontsize=6.5)
idle.set_ylabel("Latency of the second read (ns)")
legend(busy, "Second read goes to", 1)
data = rows("adapt.csv")
intervals = sorted({r["interval_ns"] for r in data})
for color, n in zip(shades(PURPLE, len(intervals)), intervals):
    x = [r for r in data if r["interval_ns"] == n]
    adapt.plot([r["reads_per_visit"] for r in x], [r["activations_per_read"] for r in x], color=color, label=f"{n:g} ns", **LINE)
log_axis(adapt.xaxis)
adapt.set(xlabel="Reads of one row before the next row", ylabel="Row activations per read", ylim=(0, 1.25))
mark(adapt, "every read reopens the row", y=1, at=.98 if DDR5 else .03, ha="right" if DDR5 else "left", va="bottom" if DDR5 else "top")
legend(adapt, "One read every")
save(fig, "second-read-latency.pdf")
save(adapt, "activations-per-read.pdf")
