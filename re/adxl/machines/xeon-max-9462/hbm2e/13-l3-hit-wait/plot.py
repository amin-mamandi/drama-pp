#!/usr/bin/env python3
"""Where an L3 hit spends its time while writers flood one bank."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BAR, DDR5, INGRESS, NOTE, RED, TOR, legend, panels, rows, save

fig, axes = panels(2, sharey=True)               # side by side: the same bars, one CHA and all CHAs
data = rows("hits.csv")
full, wait = (.68, 91.5) if DDR5 else (1.03, 61)     # GB/s of a flooded bank, ns per write
top = 1.24 * max(r["mean_ns"] for r in data) if DDR5 else 2250
for ax, chas, title in zip(axes, (1, 10), ("All requests use one CHA", "They use all 10 CHAs")):
    x = [r for r in data if r["chas"] == chas]
    names = ["0\n"] + ["1\nroom" if r["write_gbps"] < full else f"{r['writers']:.0f}\nfull" for r in x[1:]]
    idle = x[0]["mean_ns"] - x[0]["tor_ns"]
    at = range(len(x))
    ax.bar(at, [max(r["before_tor_ns"], 0) for r in x], .62, bottom=[idle + r["tor_ns"] for r in x], color=INGRESS, label="before the TOR", **BAR)
    ax.bar(at, [r["tor_ns"] for r in x], .62, bottom=idle, color=TOR, label="in the TOR", **BAR)
    ax.bar(at, [idle] * len(x), .62, color="#b8b8b8", label="core to CHA, back", **BAR)
    if chas == 1:
        fit = [(i, r["mean_ns"] - r["before_tor_ns"] + r["expected_ns"]) for i, r in enumerate(x) if r["expected_ns"] != ""]
        ax.plot([a for a, _ in fit], [b for _, b in fit], "D", ms=3.5, mfc="white", color=RED, label=f"{wait:g} ns × queue", zorder=3)
        for (a, b), r in zip(fit, [r for r in x if r["expected_ns"] != ""]):
            ax.text(a - .38, r["mean_ns"], f"{r['mean_ns']:.0f}", ha="right", va="center", fontsize=NOTE)
    for i, r in enumerate(x):
        if chas == 10 or r["expected_ns"] == "":
            ax.text(i, r["mean_ns"] + 15, f"{r['mean_ns']:.0f}", ha="center", va="bottom", fontsize=NOTE)
    ax.set_xticks(at, names)
    ax.grid(False, axis="x")
    ax.set_ylim(0, top)
    ax.text(.03, .96, title, transform=ax.transAxes, va="top", fontsize=6.5)
    ax.set_xlabel("Writers to one bank, its WPQ")
axes[0].set_ylabel("Mean L3 hit latency (ns)")
legend(axes[1], None, 1, axes[0].get_legend_handles_labels()[0])
save(fig, "l3-hit-latency.pdf")
