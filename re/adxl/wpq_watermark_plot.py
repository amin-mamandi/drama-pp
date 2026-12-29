#!/usr/bin/env python3
"""Plot the CSV file of wpq_watermark (needs matplotlib).

usage: wpq_watermark_plot.py FILE.csv OUT.pdf [LOW HIGH]

Left:   share of time with at least N entries in the queue, most readers.
Middle: average time between rises through level 4, for every number of readers.
        It is the time between two drains to nearly empty. Loads with at most one
        such rise per 1000 writes are left out.
Right:  rises through each level at the highest write rate, for every number of
        readers. LOW and HIGH (default 45 58) are the estimated marks to draw.
"""
import csv
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FuncFormatter, LogLocator

if len(sys.argv) not in (3, 5) or sys.argv[1].startswith("-"):
    sys.exit(__doc__)
low, high = (int(x) for x in sys.argv[3:5]) if len(sys.argv) == 5 else (45, 58)

COLORS = ["#17648a", "#c35c30", "#c1121f", "#000000", "#6a994e", "#a7c957", "#e09f3e", "#6c4675"]
plt.rcParams.update({"font.family": "serif", "font.size": 8, "axes.labelsize": 8,
                     "xtick.labelsize": 7, "ytick.labelsize": 7, "pdf.fonttype": 42})

loads = {}      # readers -> write GB/s -> level -> (share, rises)
with open(sys.argv[1]) as f:
    for row in csv.DictReader(f):
        loads.setdefault(int(row["readers"]), {}).setdefault(float(row["write_gbps"]), {})[
            int(row["level"])] = float(row["share_of_cycles"]), float(row["rises_per_1000_writes"])

fig, (left, middle, right) = plt.subplots(1, 3, figsize=(7.4, 2.8))
line = dict(marker="o", ms=2.2, lw=1.1)

most = loads[max(loads)]
rates = sorted(most)
if len(rates) > 6:      # spread six curves over the measured rates
    rates = [rates[round(i * (len(rates) - 1) / 5)] for i in range(6)]
for color, rate in zip(COLORS, rates):
    levels = sorted(most[rate])
    left.plot(levels, [100 * most[rate][n][0] for n in levels], color=color, lw=1.1, label=f"{rate:.2f}")
left.set(xlabel="Queue level N (entries)", ylabel="Time with at least N entries (%)", xlim=(0, 66), ylim=(0, 103))

for color, readers in zip(COLORS, sorted(loads)):
    points = [(rate, 1e3 / (v[4][1] * rate * 1e3 / 64))
              for rate, v in sorted(loads[readers].items()) if v[4][1] > 1]
    middle.plot(*zip(*points), color=color, label=readers, **line)
    top = loads[readers][max(loads[readers])]
    levels = [n for n in sorted(top) if n >= 25]
    right.plot(levels, [top[n][1] for n in levels], color=color, label=readers, **line)
middle.set_yscale("log")
middle.yaxis.set_major_locator(LogLocator(base=10))
middle.yaxis.set_minor_locator(LogLocator(base=10, subs=(2, 3, 5)))
middle.yaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:g}"))
middle.yaxis.set_minor_formatter(FuncFormatter(lambda v, _: f"{v:g}"))
middle.set(xlabel="Write rate (GB/s)", ylabel="Time between deep drains (us)", ylim=(2, 100), xlim=(0, None))
right.set(xlabel="Queue level N (entries)", ylabel="Rises to N per 1000 writes", ylim=(0, None), xlim=(25, 66))
for x, name in ((low, "low"), (high, "high")):
    right.axvline(x, color="gray", ls="--", lw=.8)
    right.text(x - .6, right.get_ylim()[1] * .97, f"{name} ~{x}", ha="right", va="top", fontsize=7)

for ax, title in ((left, "Write rate (GB/s)"), (middle, "Reader threads"), (right, "Reader threads")):
    ax.grid(True, lw=.3, alpha=.4)
    # Above the axes, so that no legend covers data.
    ax.legend(title=title, title_fontsize=7, fontsize=6.5, ncol=2, frameon=True, framealpha=.9,
              loc="lower center", bbox_to_anchor=(.5, 1.02))
fig.tight_layout()
fig.savefig(sys.argv[2], bbox_inches="tight", pad_inches=.03)
