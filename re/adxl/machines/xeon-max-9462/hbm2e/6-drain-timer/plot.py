#!/usr/bin/env python3
"""Refresh interval, and the time that writes wait in the queue."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, DDR5, LINE, ORANGE, RED, legend, line_style, log_axis, mark, rows, save, separate, shades
from matplotlib.patches import Patch

interval = 1.955 if DDR5 else 3.90       # us between refreshes of one bank, from the counter
ref, wait = separate(2)
gaps = [r["time_between_slow_reads_us"] for r in rows("refresh-gaps.csv")]
ref.hist([g for g in gaps if g < 10], bins=100, color=BLUE)
ref.axvline(interval, color=RED, ls="--", lw=.8)
ref.set(xlabel="Time between two slow reads of one bank (µs)", ylabel="Number of times seen", xlim=(0, 8))
legend(ref, None, 2, [Patch(color=BLUE, label="measured"), line_style(f"refresh counter: {interval:.2f} µs", color=RED, ls="--")])
data = rows("residence.csv")
readers = sorted({r["readers"] for r in data})
for color, n in zip(shades(ORANGE, len(readers)), readers):
    x = [r for r in data if r["readers"] == n]
    wait.plot([r["time_between_writes_us"] for r in x], [r["time_in_queue_us"] for r in x], color=color,
              label=f"{n:g} ({100 * x[0]['reads_pending']:.0f}%)", **LINE)
log_axis(wait.xaxis)
wait.set(xlabel="Time between two writes (µs)", ylabel="Average wait in the write queue (µs)", ylim=(0, 4))
mark(wait, "half of 3.9 µs", y=3.9 / 2, at=.98, ha="right", va="top" if DDR5 else "bottom")
legend(wait, "Readers (time with reads waiting)")
save(ref, "refresh-interval.pdf")
save(wait, "write-wait.pdf")
