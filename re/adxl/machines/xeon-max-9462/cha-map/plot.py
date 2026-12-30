#!/usr/bin/env python3
"""The mesh as a grid, and the L3 hit latency over it."""
import sys
sys.path.insert(0, "../hbm2e/common")
from matplotlib.patches import Patch, Rectangle
from plotstyle import COLORS, legend, plt, rows, save

tiles = rows("tiles.csv")
where = {int(t["cha"]): (t["row"], t["column"]) for t in tiles}
home = {int(t["core"]): int(t["cha"]) for t in tiles if t["core"] != ""}
colors = [COLORS[0], COLORS[1], COLORS[4], COLORS[6]]
fig, (grid, ax) = plt.subplots(1, 2, figsize=(7.4, 3.9), gridspec_kw=dict(width_ratios=[1.6, 1]))
for r in range(8):
    for c in range(8):
        grid.add_patch(Rectangle((c - .46, r - .46), .92, .92, fc="white", ec="#cccccc", lw=.5))
for t in tiles:
    has = t["core"] != ""
    grid.add_patch(Rectangle((t["column"] - .46, t["row"] - .46), .92, .92, fc=colors[int(t["cluster"])], ec="none", alpha=.85 if has else .4))
    grid.text(t["column"], t["row"] - (.14 if has else 0), f"CHA {t['cha']:.0f}", ha="center", va="center", fontsize=5, color="white" if has else "black")
    if has:
        grid.text(t["column"], t["row"] + .2, f"core {t['core']:.0f}", ha="center", va="center", fontsize=5, color="white")
grid.set(xlim=(-.55, 7.55), ylim=(7.55, -.55), xlabel="Column of the mesh", ylabel="Row of the mesh", xticks=range(8), yticks=range(8))
grid.set_aspect("equal")
grid.legend(handles=[Patch(color=c, label=f"node {i} (and {i + 4})") for i, c in enumerate(colors)] + [Patch(fc="#aaaaaa", label="light: no core"), Patch(fc="white", ec="#cccccc", label="empty: no CHA seen")],
            fontsize=6, ncol=2, frameon=True, loc="lower center", bbox_to_anchor=(.5, 1.02))
for near, color, name in ((True, COLORS[0], "same SNC cluster"), (False, COLORS[1], "another cluster")):
    x, y = [], []
    for r in rows("latency.csv"):
        a, k = home[int(r["core"])], int(r["cha"])
        if (a // 10 == k // 10) == near:
            x.append(abs(where[a][0] - where[k][0]) + abs(where[a][1] - where[k][1]))
            y.append(r["cycles"] / 2.7)
    ax.plot(x, y, ".", ms=2.5, color=color, label=name)
ax.set(xlabel="Distance from core to CHA (grid steps)", ylabel="L3 hit latency (ns)", ylim=(0, None))
ax.grid(True, lw=.3, alpha=.4)
legend(ax, "The CHA is in")
save(fig)
