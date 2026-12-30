#!/usr/bin/env python3
"""The hidden counters against known values: commands per bank, and queue levels."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BAR, BLUE, DDR5, GREEN, ORANGE, legend, log_axis, rows, save, separate

(bank,), (level,) = separate(1), separate()
data = rows("per-bank.csv")
for k, (color, kind) in enumerate(((BLUE, "read"), (ORANGE, "write"))):
    # Umask 0x40 + bank counts one bank. The other codes in the file count a group or a rank.
    seen = [100 * r["share_of_commands"] for r in data if r["kind"] == kind and 0x40 <= int(r["umask"], 16) < 0x60]
    bank.bar([i + (k - .5) * .42 for i in range(len(seen))], seen, .42, color=color, label=f"{kind}s", **BAR)
bank.set(xlabel="Bank that is accessed", ylabel="Commands seen by its counter (%)", ylim=(0, 105), xlim=(-.7, 31.7), xticks=range(0, 32, 4))
bank.grid(False, axis="x")
legend(bank, "Commands of one bank")
clock = 1100 if DDR5 else 800
for color, queue, marker in ((GREEN, "RPQ", "o"), (ORANGE, "WPQ", "s")):
    x = [r for r in rows("levels.csv") if r["queue"] == queue and r["threshold_counter"] > .05]
    level.plot([100 * r["threshold_counter"] / clock for r in x], [100 * r["hidden_counter"] / clock for r in x], marker, ms=3.2, mfc="none", mew=.8,
               color=color, label={"RPQ": "read queue", "WPQ": "write queue"}[queue])
log_axis(level.xaxis, ())
log_axis(level.yaxis, ())
ends = [min(level.get_xlim()[0], level.get_ylim()[0]), 200]
level.plot(ends, ends, color="#555555", ls="--", lw=.8, zorder=1)
level.set(xlabel="Documented counter: time at level ≥ N (%)", ylabel="Hidden counter: the same (%)", xlim=ends, ylim=ends)
legend(level, "N = 1, 2, 4 ... 64 (dashed: equal)")
save(bank, "per-bank-counters.pdf")
save(level, "level-counters.pdf")
