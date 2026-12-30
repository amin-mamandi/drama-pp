#!/usr/bin/env python3
"""Plot the CSV file of wpq_watermark (needs matplotlib).

usage: wpq_watermark_plot.py FILE.csv PREFIX [DEPTH LOW HIGH]

PREFIX-queue-level.pdf:  share of time with at least N writes in the queue, most readers.
PREFIX-drain-period.pdf: average time between rises through level 4, for every number of readers.
        It is the time between two drains to nearly empty. Loads with at most one
        such rise per 1000 writes are left out.
PREFIX-drain-marks.pdf:  rises through each level at the highest write rate, for every number of
        readers.
DEPTH is the size of the queue. LOW and HIGH are the drain marks to draw, from other
tests. The default is 64 45 55, for HBM2e.
"""
import csv
import os
import sys

if len(sys.argv) not in (3, 6) or sys.argv[1].startswith("-"):
    sys.exit(__doc__)
from plotstyle import BLUE, LINE, ORANGE, legend, log_axis, mark, save, separate, shades

depth, low, high = (int(x) for x in sys.argv[3:]) if len(sys.argv) == 6 else (64, 45, 55)
loads = {}      # readers -> write GB/s -> level -> (share, rises)
with open(sys.argv[1]) as f:
    for row in csv.DictReader(f):
        loads.setdefault(int(row["readers"]), {}).setdefault(float(row["write_gbps"]), {})[
            int(row["level"])] = float(row["share_of_cycles"]), float(row["rises_per_1000_writes"])

left, middle, right = separate(3)
most = loads[max(loads)]
rates = sorted(most)
if len(rates) > 6:      # spread six curves over the measured rates
    rates = [rates[round(i * (len(rates) - 1) / 5)] for i in range(6)]
for color, rate in zip(shades(ORANGE, len(rates)), rates):
    levels = sorted(most[rate])
    left.plot(levels, [100 * most[rate][n][0] for n in levels], color=color, lw=1.2, label=f"{rate:.2f}")
left.set(xlabel="Writes waiting in the queue, N (entries)", ylabel="Time with at least N writes (%)", xlim=(0, depth + 2), ylim=(0, 103))

first = max(1, low - 20)
for color, readers in zip(shades(BLUE, len(loads)), sorted(loads)):
    points = [(rate, 1e3 / (v[4][1] * rate * 1e3 / 64))
              for rate, v in sorted(loads[readers].items()) if v[4][1] > 1]
    if points:
        middle.plot(*zip(*points), color=color, label=readers, **LINE)
    top = loads[readers][max(loads[readers])]
    levels = [n for n in sorted(top) if first <= n <= depth + 2]
    right.plot(levels, [top[n][1] for n in levels], color=color, label=readers, **LINE)
log_axis(middle.yaxis)
middle.set(xlabel="Write rate (GB/s)", ylabel="Time between drains to empty (µs)", xlim=(0, None))
right.set(xlabel="Queue level N (entries)", ylabel="Rises to level N per 1000 writes", ylim=(0, None), xlim=(first, depth + 2))
right.margins(y=.12)
right.set_ylim(0, right.get_ylim()[1] * 1.12)
mark(right, f"stops\n~{low}", x=low, at=.98, va="top")
mark(right, f"starts\n{high}", x=high, at=.98, va="top", ha="left" if high - low < 8 else "right")

legend(left, f"Writes (GB/s), {max(loads)} readers", 2)
legend(middle, "Reader threads", 3)
legend(right, "Reader threads", 1)
for ax, name in ((left, "queue-level"), (middle, "drain-period"), (right, "drain-marks")):
    save(ax, os.path.abspath(f"{sys.argv[2]}-{name}.pdf"))
