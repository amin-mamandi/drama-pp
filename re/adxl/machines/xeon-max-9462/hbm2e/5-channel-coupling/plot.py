#!/usr/bin/env python3
"""Write queue of pseudo-channel B, for different loads on pseudo-channel A."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import AMBER, BAR, BLACK, BLUE, DDR5, GREEN, RED, legend, rows, save, separate, shades

data = [r for r in rows("levels.csv") if r["pch"] == "B"]
cases = ((BLACK, "none", "none", "none"), (BLUE, "reads", "A: reads", "A:\nreads"),
         (AMBER, "reads+slow_writes", "A: reads + slow writes", "A: slow\nwrites"),
         (RED, "reads+fast_writes", "A: reads + fast writes", "A: fast\nwrites"),
         (GREEN, "C:reads+fast_writes", "another channel (control)", "other\nchannel"))
share, period = separate(2)
for color, key, name, _ in cases:
    x = [r for r in data if r["load_on_a"] == key and r["b_gap_cycles"] == 250]
    share.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=color, lw=1.2, label=name, ls="--" if color == GREEN else "-")
share.set(xlabel="Writes waiting in the queue of B, N (entries)", ylabel="Time with at least N writes (%)", xlim=(0, 50), ylim=(0, 103))
legend(share, "Extra load")
for k, (color, gap, name) in enumerate(zip(shades(BLUE, 2), (400, 250), ("0.43 GB/s", "0.69 GB/s"))):
    def value(key):
        x = [r for r in data if r["load_on_a"] == key and r["b_gap_cycles"] == gap]
        if DDR5:        # the queue does not empty between drains, so show its average level
            return sum(r["share_of_cycles"] for r in x)
        return next(1 / r["rises_per_us"] for r in x if r["level"] == 4)
    y = [value(key) for _, key, _, _ in cases]
    period.bar([i + (k - .5) * .38 for i in range(len(y))], y, .38, color=color, label=name, **BAR)
    for i, v in enumerate(y):
        period.text(i + (k - .5) * .38, v, f"{v:.0f}" if DDR5 else f"{v:.1f}", ha="center", va="bottom", fontsize=5.8)
period.set_xticks(range(len(cases)), [c[3] for c in cases])
period.margins(y=.12)
period.grid(False, axis="x")
period.set(xlabel="Extra load", ylabel="Average queue level of B (entries)" if DDR5 else "Time between drains of B (µs)")
legend(period, "Write rate of B")
save(share, "queue-level.pdf")
save(period, "load-comparison.pdf")
