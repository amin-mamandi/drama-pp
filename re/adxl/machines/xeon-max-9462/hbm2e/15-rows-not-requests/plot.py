#!/usr/bin/env python3
"""Harm to another core against the write rate, the rate of opened rows, and the bank time that both need."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import RED, legend, panels, rows, save, shades

ROW, LINE_NS = 52, 9.2                           # bank time in ns, fitted to the five floods (README.md)
fig, axes = panels(3, sharey=True)               # side by side: the same points on three scales
data = rows("rows.csv")
idle = max(r["l3_hits"] for r in data)
for color, n in zip(reversed(shades(RED, 5)), (1, 2, 4, 8, 16)):
    x = sorted((r for r in data if r["lines_per_row"] == n), key=lambda r: r["offered_gbps"] or 99)
    for ax, value in zip(axes, (lambda r: r["write_gbps"] / 64e-3, lambda r: r["rows_per_us"],
                              lambda r: (ROW * r["rows_per_us"] + LINE_NS * r["write_gbps"] / 64e-3) / 10)):
        ax.plot([value(r) for r in x], [100 * r["l3_hits"] / idle for r in x], color=color, label=f"{n}", marker="o", ms=2.2, lw=.8)
axes[0].set(xlabel="Writes per µs", ylabel="L3 hits of another\ncore, vs. idle (%)", ylim=(0, 108), xlim=(0, None))
axes[1].set(xlabel="Rows opened per µs", xlim=(0, None))
axes[2].set(xlabel="Bank time used (%)", xlim=(0, 108))
legend(axes[2], "Lines per row", 2)
save(fig, "harm-vs-rows.pdf")
