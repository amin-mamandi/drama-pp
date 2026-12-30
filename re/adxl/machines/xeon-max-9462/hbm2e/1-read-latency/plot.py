#!/usr/bin/env python3
"""Read latency under writes: by write rate, as a distribution, and over time."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLACK, BLUE, DDR5, LINE, ORANGE, RED, legend, line_style, log_axis, mark, rows, save, separate

data = rows("summary.csv")
rate, dist, trace = separate(3)
for color, key, name in ((RED, "same", "same pseudo-channel"), (ORANGE, "other_pch", "other pseudo-channel"),
                         (BLUE, "other_channel", "other channel")):
    x = [r for r in data if r["target"] == key and r["load"] != "idle"]
    rate.plot([r["write_gbps"] for r in x], [r["p99_ns"] for r in x], color=color, label=name, **LINE)
idle = next(r["p99_ns"] for r in data if r["load"] == "idle")
log_axis(rate.yaxis)
rate.set(xlabel="Write rate of the loaded pseudo-channel (GB/s)", ylabel="99th-percentile read latency (ns)", ylim=(200, 2500))
mark(rate, "idle machine", y=idle, at=.98, ha="right", va="bottom" if DDR5 else "top", color=BLACK)
legend(rate, "The timed reads go to", 1)


def speed(gap):
    return next(r["write_gbps"] for r in data if r["load"] == "reads+writes" and r["gap_cycles"] == gap and r["target"] == "same")


d = rows("distribution.csv")
for color, load, gap, name in ((BLACK, "idle", -1, "none (idle)"), (BLUE, "reads", -1, "reads only"),
                               (ORANGE, "reads+writes", 180, f"+ {speed(180):.1f} GB/s writes"), (RED, "reads+writes", 85, f"+ {speed(85):.1f} GB/s writes")):
    x = [r for r in d if r["load"] == load and r["gap_cycles"] == gap and r["target"] == "same" and r["quantile"] < 1]
    dist.plot([r["ns"] for r in x], [100 * (1 - r["quantile"]) for r in x], color=color, lw=1.1, label=name)
log_axis(dist.xaxis)
log_axis(dist.yaxis, ())
dist.set(xlabel="Read latency (ns)", ylabel="Reads slower than this (%)", xlim=(90, 6000))
legend(dist, "Load on the same pseudo-channel")

t = [r for r in rows("trace.csv") if r["load"] == "reads+writes" and r["gap_cycles"] == 180 and r["time_us"] < 40]
trace.vlines([r["time_us"] for r in t], 0, [r["ns"] for r in t], color=ORANGE, lw=.6)
trace.set(xlabel="Time (µs)", ylabel="Latency of each read (ns)", ylim=(0, None), xlim=(0, 40))
legend(trace, None, 1, [line_style(f"reads + {speed(180):.1f} GB/s writes", color=ORANGE)])
save(rate, "p99-vs-write-rate.pdf")
save(dist, "latency-distribution.pdf")
save(trace, "latency-over-time.pdf")
