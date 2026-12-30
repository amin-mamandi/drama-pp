#!/usr/bin/env python3
"""What a pause of the writers gives the victim, and what it costs the writers."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLACK, BLUE, GREEN, LINE, ORANGE, legend, log_axis, rows, save, separate, shades

trade, pause = separate(2)
data = rows("pause.csv")
idle = max(r["l3_hits"] for r in data)
full = {n: next(r["write_gbps"] for r in data if r["kind"] == "none" and r["writers"] == n) for n in (1, 4)}


def point(r):
    return 100 * r["write_gbps"] / full[r["writers"]], 100 * r["l3_hits"] / idle


for kind, color, name, style in (("monitor", ORANGE, "software monitor", dict(marker="s", ms=2.8, lw=.8)), ("fast", BLUE, "fast stop at 64 writes", dict(marker="o", ms=2.8, lw=.8)),
                                 ("paced", GREEN, "constant pace", dict(marker="^", ms=3, lw=0)), ("none", BLACK, "no control", dict(marker="x", ms=4, lw=0))):
    p = [point(r) for r in data if r["kind"] == kind and r["writers"] == 4 and (kind != "fast" or r["level"] == 64)]
    trade.plot([a for a, _ in p], [b for _, b in p], color=color, label=name, **style)
trade.set(xlabel="Write rate that is left, vs. no control (%)", ylabel="L3 hits of the victim,\nvs. idle (%)", xlim=(0, 106), ylim=(0, 108))
legend(trade, "4 writers, one bank", 1)
for color, level in zip(shades(BLUE, 3), (32, 64, 128)):
    x = [r for r in data if r["kind"] == "fast" and r["writers"] == 4 and r["level"] == level]
    pause.plot([r["pause_us"] for r in x], [point(r)[0] for r in x], color=color, label=f"{level} writes", **LINE)
pause.set_xscale("log")
log_axis(pause.xaxis, subs=(2, 5))
pause.set(xlabel="Length of one stop (µs)", ylabel="Write rate that is left,\nvs. no control (%)", ylim=(0, 108))
legend(pause, "Stop at a backlog of", 1)
save(trade, "victim-vs-cost.pdf")
save(pause, "cost-vs-pause.pdf")
