# Latency of row misses that compete with other reads, and row hits per activation.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, log_axis, panels, rows, save

data = rows("latency.csv")
names = {"one_open_row": "row hits, same bank", "random_rows": "row misses, same bank", "other_bank": "row hits, other bank"}
fig, (lat, act) = panels(2, 6.6)
alone = next(r for r in data if r["threads"] == 0)
for color, (key, name) in zip(COLORS, names.items()):
    x = [alone] + [r for r in data if r["stream"] == key and r["probe"] == 1 and r["threads"]]
    lat.plot([r["threads"] for r in x], [r["mean_ns"] for r in x], color=color, label=name, **LINE)
    lat.plot([r["threads"] for r in x], [r["p99_ns"] for r in x], color=color, ls=":", lw=1.1)
lat.set(xlabel="Competing reader threads", ylabel="Probe latency (ns): mean, 99th pct. (dotted)", ylim=(0, None))
legend(lat, "Competing reads", 1)
for color, probe, name in ((COLORS[0], 0, "without the probe"), (COLORS[1], 1, "with the probe")):
    x = [r for r in data if r["stream"] == "one_open_row" and r["probe"] == probe and r["threads"]]
    act.plot([r["threads"] for r in x], [r["reads_per_activation"] for r in x], color=color, label=name, **LINE)
log_axis(act.yaxis)
act.set(xlabel="Threads that read one row", ylabel="Reads per row activation")
legend(act, "Row hits, same bank")
save(fig)
