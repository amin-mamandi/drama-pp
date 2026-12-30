#!/usr/bin/env python3
"""Bandwidth of each core, and the harm to a victim, when different cores are stopped; many small writers."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import AMBER, BAR, BLUE, LINE, NOTE, RED, legend, log_axis, mark, rows, save, separate, shades

harm, rate, small = separate(3)
data = rows("cores.csv")
idle = max(r["l3_hits"] for r in data)
cases = [("4 streamers", "streamers\nonly"), ("4 streamers, cause", "streamers\n+ cause"), ("stop one streamer", "stop one\nstreamer"),
         ("stop the cause", "stop the\ncause"), ("slow the cause to 0.8 GB/s", "cause at\n0.8 GB/s")]
x = [next(r for r in data if r["case"] == c) for c, _ in cases]
harm.bar(range(len(x)), [100 * r["l3_hits"] / idle for r in x], .55, color=[RED if r["l3_hits"] < .5 * idle else BLUE for r in x], **BAR)
for i, r in enumerate(x):
    harm.text(i, 100 * r["l3_hits"] / idle + 1.5, f"{100 * r['l3_hits'] / idle:.0f}", ha="center", va="bottom", fontsize=NOTE)
harm.set(ylabel="L3 hits of the victim,\nvs. idle (%)", ylim=(0, 116))
for k, (key, color, name) in enumerate((("stream_gbps_each", AMBER, "each streaming core"), ("cause_gbps", RED, "the core that floods one bank"))):
    at = [i + (k - .5) * .36 for i, r in enumerate(x) if r[key] > 0]
    y = [r[key] for r in x if r[key] > 0]
    rate.bar(at, y, .36, color=color, label=name, **BAR)
    for a, v in zip(at, y):
        rate.text(a, v * 1.1, f"{v:.2f}" if v < 10 else f"{v:.0f}", ha="center", va="bottom", fontsize=NOTE)
rate.set(ylabel="Bandwidth of\none core (GB/s)")
rate.set_ylim(.05, 60)
log_axis(rate.yaxis, subs=())
rate.set_ylim(.05, 60)
legend(rate, None, 2, outside=True)
for ax in (harm, rate):
    ax.set_xticks(range(len(cases)), [n for _, n in cases])
    ax.grid(False, axis="x")
data = rows("small-writers.csv")
for color, n in zip(shades(RED, 4), (1, 2, 4, 8)):
    y = [r for r in data if r["writers"] == n and r["offered_total_gbps"] <= 1.5]
    small.plot([r["offered_total_gbps"] for r in y], [100 * r["l3_hits"] / idle for r in y], color=color, label=f"{n}", **LINE)
mark(small, "limit of the bank", x=1.05, at=.3, ha="right")
small.set(xlabel="Writes sent to the bank by all writers together (GB/s)", ylabel="L3 hits of the victim,\nvs. idle (%)", ylim=(0, 108))
legend(small, "Writers that share the rate", 2)
save(harm, "victim-by-case.pdf")
save(rate, "bandwidth-by-case.pdf")
save(small, "small-writers.pdf")
