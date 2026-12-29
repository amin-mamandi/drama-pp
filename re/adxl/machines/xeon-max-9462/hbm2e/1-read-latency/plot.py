# Read latency under writes: by write rate, by location, and over time.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, log_axis, panels, rows, save

data = rows("summary.csv")
names = {"same": "same pseudo-channel", "other_pch": "other pseudo-ch., same channel", "other_channel": "other channel"}
fig, (rate, dist, trace) = panels(3)
for color, (key, name) in zip(COLORS, names.items()):
    x = [r for r in data if r["target"] == key and r["load"] != "idle"]
    rate.plot([r["write_gbps"] for r in x], [r["p99_ns"] for r in x], color=color, label=name, **LINE)
rate.axhline(next(r["p99_ns"] for r in data if r["load"] == "idle"), color="gray", ls="--", lw=.8, label="idle")
log_axis(rate.yaxis)
rate.set(xlabel="Write rate (GB/s)", ylabel="Read latency, 99th percentile (ns)", ylim=(200, 3000))
legend(rate, "Probe reads go to", 1)

cases = [("idle", -1, "idle"), ("reads", -1, "reads"), ("reads+writes", 180, "+ 0.96 GB/s writes"), ("reads+writes", 85, "+ 2.0 GB/s writes")]
d = rows("distribution.csv")
for color, (load, gap, name) in zip(COLORS, cases):
    x = [r for r in d if r["load"] == load and r["gap_cycles"] == gap and r["target"] == "same" and r["quantile"] < 1]
    dist.plot([r["ns"] for r in x], [100 * (1 - r["quantile"]) for r in x], color=color, lw=1.1, label=name)
log_axis(dist.xaxis)
log_axis(dist.yaxis, ())
dist.set(xlabel="Read latency (ns)", ylabel="Reads slower than this (%)", xlim=(100, 6000))
legend(dist, "Load on the same pseudo-channel")

t = [r for r in rows("trace.csv") if r["load"] == "reads+writes" and r["gap_cycles"] == 180 and r["time_us"] < 40]
trace.vlines([r["time_us"] for r in t], 0, [r["ns"] for r in t], color=COLORS[0], lw=.7)
trace.set(xlabel="Time (us), 0.96 GB/s writes", ylabel="Latency of each read (ns)", ylim=(0, None), xlim=(0, 40))
save(fig)
