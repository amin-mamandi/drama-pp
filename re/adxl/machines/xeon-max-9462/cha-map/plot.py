#!/usr/bin/env python3
"""The mesh as a grid, the L3 hit latency from every core to every CHA, and over the distance."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../.."))
from matplotlib.patches import Patch, Rectangle
from statistics import mean, median, quantiles
from plotstyle import AMBER, BLUE, GREEN, LINE, ORANGE, WIDTH, legend, plt, rows, save, separate

tiles = rows("tiles.csv")
where = {int(t["cha"]): (t["row"], t["column"]) for t in tiles}
home = {int(t["core"]): int(t["cha"]) for t in tiles if t["core"] != ""}
colors = [BLUE, ORANGE, GREEN, AMBER]
fig, grid = plt.subplots(figsize=(WIDTH, 2.35))
for r in range(8):
    for c in range(8):
        grid.add_patch(Rectangle((c - .47, r - .47), .94, .94, fc="#f4f4f4", ec="#c8c8c8", lw=.4))
for t in tiles:
    has = t["core"] != ""
    x, y, color = t["column"], t["row"], colors[int(t["cluster"])]
    grid.add_patch(Rectangle((x - .47, y - .47), .94, .94, fc=color, ec="black", lw=.4, alpha=1 if has else .45))
    dark = "white" if has and color != AMBER else "black"
    grid.text(x, y - (.2 if has else 0), f"CHA {t['cha']:.0f}", ha="center", va="center", fontsize=5.4, color=dark)
    if has:
        grid.text(x, y + .22, f"core {t['core']:.0f}", ha="center", va="center", fontsize=5.4, color=dark)
grid.set(xlim=(-.55, 7.55), ylim=(7.55, -.55), xlabel="Column of the mesh", ylabel="Row of the mesh", xticks=range(8), yticks=range(8))
grid.tick_params(length=0)
legend(grid, "SNC cluster (its DDR5 node, HBM2e node)", 3, [Patch(fc=c, ec="black", lw=.4, label=f"nodes {i}, {i + 4}") for i, c in enumerate(colors)]
       + [Patch(fc="#bbbbbb", ec="black", lw=.4, label="light: no core"), Patch(fc="#f4f4f4", ec="#c8c8c8", label="grey: no CHA seen")], outside=True)
save(fig, "mesh.pdf")

# Latency of every pair. Cores and CHAs are numbered cluster by cluster.
ns = [[0] * 40 for _ in range(32)]
for r in rows("latency.csv"):
    ns[int(r["core"])][int(r["cha"])] = r["cycles"] / 2.7
fig, heat = plt.subplots(figsize=(WIDTH, 1.95))
image = heat.pcolormesh(ns, cmap="YlOrRd", edgecolors="white", linewidth=.3)
bar = fig.colorbar(image, pad=.02, fraction=.05)
bar.set_label("L3 hit latency (ns)", labelpad=1)
bar.outline.set_linewidth(.5)
for i in range(4):
    heat.add_patch(Rectangle((10 * i, 32.5), 10, 1.4, fc=colors[i], ec="white", lw=.6, clip_on=False))
    heat.add_patch(Rectangle((-1.6, 8 * i), 1.25, 8, fc=colors[i], ec="white", lw=.6, clip_on=False))
    for k in range(4):
        average = mean(ns[c][h] for c in range(8 * i, 8 * i + 8) for h in range(10 * k, 10 * k + 10))
        heat.text(10 * k + 5, 8 * i + 4, f"{average:.0f}", ha="center", va="center", fontsize=7, fontweight="bold",
                  bbox=dict(boxstyle="square,pad=.2", fc="white", ec="black", lw=.4))
    if i:
        heat.axvline(10 * i, color="black", lw=.8)
        heat.axhline(8 * i, color="black", lw=.8)
heat.set(xlim=(0, 40), ylim=(32, 0), xticks=[10 * i + 5 for i in range(4)], yticks=[8 * i + 4 for i in range(4)],
         xlabel="CHA that holds the line", ylabel="Core that reads")
heat.set_xticklabels([f"cluster {i}" for i in range(4)])
heat.set_yticklabels([f"cluster {i}" for i in range(4)], rotation=90, va="center")
heat.tick_params(length=0, pad=7)
legend(heat, None, 1, [Patch(fc="white", ec="black", lw=.4, label="average of the 8 × 10 pairs (ns)")], outside=True)
save(fig, "latency-heatmap.pdf")

# Latency over the distance: median, and range of the middle 80%.
ax, = separate()
for near, color, name in ((False, ORANGE, "another cluster"), (True, BLUE, "the core's own cluster")):
    steps = {}
    for core, line in enumerate(ns):
        for cha, value in enumerate(line):
            a = home[core]
            if (a // 10 == cha // 10) == near:
                steps.setdefault(abs(where[a][0] - where[cha][0]) + abs(where[a][1] - where[cha][1]), []).append(value)
    x = sorted(steps)
    tens = [quantiles(steps[d], n=10, method="inclusive") if len(steps[d]) > 1 else steps[d] * 9 for d in x]
    ax.fill_between(x, [t[0] for t in tens], [t[-1] for t in tens], color=color, alpha=.2, lw=0)
    ax.plot(x, [median(steps[d]) for d in x], color=color, label=name, **LINE)
ax.set(xlabel="Distance from core to CHA (steps in the mesh)", ylabel="L3 hit latency (ns)", ylim=(0, 125), xlim=(-.3, 14.3))
legend(ax, "CHA is in (band: middle 80%)")
save(ax, "latency-vs-distance.pdf")
