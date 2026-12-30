#!/usr/bin/env python3
"""Entries in the read queue, for different numbers of banks and readers."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, LINE, legend, mark, rows, save, separate, shades

data = rows("levels.csv")
share, top = separate(2)
banks = sorted({r["banks"] for r in data})
readers = sorted({r["readers"] for r in data})
for color, b in zip(shades(BLUE, len(banks)), banks):
    x = [r for r in data if r["banks"] == b and r["readers"] == readers[-1] and r["level"] <= 40]
    share.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=color, label=f"{b:g}", **LINE)
    y = [max(r["level"] for r in data if r["banks"] == b and r["readers"] == n and r["share_of_cycles"] > 0) for n in readers]
    top.plot(readers, y, color=color, label=f"{b:g}", **LINE)
share.set(xlabel="Reads waiting in the queue, N (entries)", ylabel="Time with at least N reads waiting (%)", ylim=(0, 103), xlim=(0, 42))
mark(share, "limit: 35", x=35, at=.93, ha="left")
top.set(xlabel="Reader threads", ylabel="Highest queue level seen (entries)", ylim=(0, 40), xlim=(0, None))
mark(top, "queue limit: 35 entries", y=35, at=.02, ha="left")
legend(share, f"Banks that are read ({readers[-1]:g} readers)", 3)
legend(top, "Banks that are read", 3)
save(share, "queue-level.pdf")
save(top, "highest-level.pdf")
