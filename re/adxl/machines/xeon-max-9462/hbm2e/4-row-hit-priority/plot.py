#!/usr/bin/env python3
"""Latency of row misses that compete with other reads, and row hits per activation."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, GREEN, LINE, ORANGE, PURPLE, RED, legend, line_style, log_axis, rows, save, separate

data = rows("latency.csv")
lat, act = separate(2)
alone = next(r for r in data if r["threads"] == 0)
handles = []
for color, key, name in ((BLUE, "one_open_row", "row hits, same bank"), (RED, "random_rows", "row misses, same bank"), (GREEN, "other_bank", "row hits, other bank")):
    x = [alone] + [r for r in data if r["stream"] == key and r["probe"] == 1 and r["threads"]]
    handles += lat.plot([r["threads"] for r in x], [r["mean_ns"] for r in x], color=color, label=name, **LINE)
    lat.plot([r["threads"] for r in x], [r["p99_ns"] for r in x], color=color, ls=":", lw=1.1)
lat.set(xlabel="Threads that send competing reads", ylabel="Latency of a row miss (ns)", ylim=(0, None), xlim=(0, None))
legend(lat, "Competing reads", 2, handles + [line_style("mean (solid), 99th pct. (dotted)", ls=":")])
for color, probe, name in ((ORANGE, 0, "row hits only"), (PURPLE, 1, "row hits + row misses")):
    x = [r for r in data if r["stream"] == "one_open_row" and r["probe"] == probe and r["threads"]]
    act.plot([r["threads"] for r in x], [r["reads_per_activation"] for r in x], color=color, label=name, **LINE)
log_axis(act.yaxis)
act.set(xlabel="Threads that read one row", ylabel="Reads per row activation", xlim=(0, None))
legend(act, "Load on the bank")
save(lat, "row-miss-latency.pdf")
save(act, "reads-per-activation.pdf")
