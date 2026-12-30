#!/usr/bin/env python3
"""Where writes wait, and what that does to the reads of another core."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import AMBER, BAR, BLUE, DDR5, INGRESS, LINE, RED, TOR, WPQ, legend, line_style, mark, rows, save, separate

fill, share, victim = separate(3)
x = [r for r in rows("bursts.csv") if r["chas"] == 1]
for color, key, name, limit in ((WPQ, "wpq_peak", "write queue (WPQ)", 40 if DDR5 else 64), (TOR, "tor_peak", "TOR of the CHA", 26), (INGRESS, "ingress_peak", "CHA ingress", None)):
    fill.plot([r["burst"] for r in x], [r[key] for r in x], color=color, label=name, **LINE)
    if limit:
        mark(fill, f"{limit}", y=limit, at=.985, ha="right", color=color)
fill.set(xlabel="Writes sent in one burst (cache lines)", ylabel="Highest level seen (entries)", ylim=(0, 48 if DDR5 else 72), xlim=(0, None))
legend(fill, "Queue (all writes use one CHA)")

x = rows("tor-levels.csv")
share.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=TOR, **LINE)
share.set(xlabel="Writes in the TOR, N (entries)", ylabel="Time with at least N writes (%)", ylim=(0, 104), xlim=(0, 32))
mark(share, "limit: 26", x=26, at=.5)
legend(share, None, 1, [line_style("4 writers, one CHA", color=TOR, **LINE)])

data = rows("throughput.csv")
floods = [(AMBER, "1 writer, 0.66 GB/s, not full" if DDR5 else "1 writer, 1.0 GB/s, not full", "1 writer, WPQ not full"), (RED, "1 writer, all CHAs", "1 writer, WPQ full"), (BLUE, "10 readers, all CHAs", "10 readers, one bank")]
if DDR5:
    targets = [("L3 hit", "L3 hit"), ("HBM", "HBM2e"), ("DDR5, other channel", "DDR5, other\nchannel"), ("DDR5, same sub-channel, other bank", "DDR5, other\nbank")]
else:
    targets = [("L3 hit", "L3 hit"), ("DDR5", "DDR5"), ("HBM, other channel", "HBM, other\nchannel"), ("HBM, same pseudo-channel, other bank", "HBM, other\nbank")]


def value(flood, target):
    return next(r["reads_per_us"] for r in data if r["flood"] == flood and r["target"] == target)


for k, (color, key, name) in enumerate(floods):
    y = [100 * value(key, t) / value("idle", t) for t, _ in targets]
    at = [i + (k - 1) * .28 for i in range(len(targets))]
    victim.bar(at, y, .28, color=color, label=name, **BAR)
    for a, v in zip(at, y):
        victim.text(a, v + 1, f"{v:.0f}", ha="center", va="bottom", fontsize=5.5)
victim.set_xticks(range(len(targets)), [n for _, n in targets])
victim.grid(False, axis="x")
victim.set(xlabel="What the other core reads", ylabel="Reads per second, vs. idle (%)", ylim=(0, 112))
legend(victim, f"Load on one {'DDR5' if DDR5 else 'HBM'} bank")
save(fill, "queue-fill.pdf")
save(share, "tor-level.pdf")
save(victim, "other-core-reads.pdf")
