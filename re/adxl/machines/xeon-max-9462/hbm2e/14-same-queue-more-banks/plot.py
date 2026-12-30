#!/usr/bin/env python3
"""Harm to another core, and the level of the write queue, against the number of banks that the writers use."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import AMBER, LINE, RED, legend, rows, save, separate, shades

harm, level = separate(2)
data = rows("banks.csv")
idle = next(r["L3 hit"] for r in data if r["load"] == "idle")
series = [(c, f"{n} writer{'s' * (n > 1)}", "flood", n) for c, n in zip(shades(RED, 3), (1, 4, 8))] + [(AMBER, "1 writer, 2 GB/s", "paced", 1)]
for color, name, load, n in series:
    x = [r for r in data if r["load"] == load and r["writers"] == n]
    harm.plot([r["banks"] for r in x], [100 * r["L3 hit"] / idle for r in x], color=color, label=name, **LINE)
    level.plot([r["banks"] for r in x], [100 * r["wpq_55"] for r in x], color=color, label=name, **LINE)
for ax in (harm, level):
    ax.set_xscale("log", base=2)
    ax.set_xticks([1, 2, 4, 8, 16, 32], ["1", "2", "4", "8", "16", "32"])
    ax.set(xlabel="Banks that the writers use", ylim=(0, 108))
    legend(ax, "Load")
harm.set_ylabel("L3 hits of another\ncore, vs. idle (%)")
level.set_ylabel("Time with ≥55 writes\nin the WPQ (%)")
save(harm, "harm-vs-banks.pdf")
save(level, "queue-vs-banks.pdf")
