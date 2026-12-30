#!/usr/bin/env python3
"""How often the TOR of one CHA holds at least N entries."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, LINE, ORANGE, PURPLE, RED, legend, log_axis, mark, rows, save, separate

ax, = separate()
data = rows("levels.csv")
for color, case, kind, name in ((ORANGE, "4 writers", "all", "4 writers"), (BLUE, "8 readers", "all", "8 readers"),
                                (PURPLE, "4 writers, 1 evictor", "all", "4 writers + evictor"),
                                (RED, "4 writers, 1 evictor", "non-temporal writes", "same, only the writes")):
    x = [r for r in data if r["case"] == case and r["requests"] == kind and r["share_of_cycles"] > 1e-6]
    ax.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=color, label=name, **LINE)
ax.set(xlabel="Requests in the TOR of one CHA, N (entries)", ylabel="Time with at least N requests (%)", xlim=(15, 32))
log_axis(ax.yaxis, subs=())
mark(ax, "limit for reads\nand writes: 26", x=26, at=.2)
legend(ax, "Load on one CHA")
save(ax, "tor-level.pdf")
