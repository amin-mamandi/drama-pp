#!/usr/bin/env python3
"""L3 hits of another core after a burst of writes to one bank; bursts with the same average rate."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import LINE, RED, legend, log_axis, rows, save, separate, shades

time, burst = separate(2)
data = rows("timeline.csv")
for color, n in zip(shades(RED, 4), (128, 256, 512, 1024)):
    x = [r for r in data if r["chas"] == 1 and r["burst"] == n and r["time_us"] < 70]
    time.plot([r["time_us"] for r in x], [r["p50_ns"] for r in x], color=color, lw=.9, label=f"{n}")
time.set(xlabel="Time since the start of the burst (µs)", ylabel="Median latency of an\nL3 hit (ns)", xlim=(0, 70), ylim=(0, None))
legend(time, "Writes in the burst", 2)
data = rows("same-rate.csv")
top = max(r["l3_hits"] for r in data)
for color, a in zip(shades(RED, 3), (.25, .5, 1)):
    x = [r for r in data if r["average_gbps"] == a]
    burst.plot([r["burst"] for r in x], [100 * r["l3_hits"] / top for r in x], color=color, label=f"{a:g} GB/s", **LINE)
burst.set_xscale("log", base=2)
burst.set_xticks([16, 32, 64, 128, 256, 512, 1024, 2048], ["16", "32", "64", "128", "256", "512", "1024", "2048"])
burst.set(xlabel="Writes in one burst", ylabel="L3 hits of the victim,\nvs. idle (%)", ylim=(0, 108))
legend(burst, "Average write rate", 1)
save(time, "latency-after-burst.pdf")
save(burst, "same-average-rate.pdf")
