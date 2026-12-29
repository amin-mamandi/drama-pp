# Where writes wait, and what that does to the reads of another core.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, log_axis, panels, rows, save

fig, (fill, share, victim) = panels(3)
x = [r for r in rows("bursts.csv") if r["chas"] == 1]
for color, key, name in ((COLORS[0], "wpq_peak", "WPQ"), (COLORS[1], "tor_peak", "TOR"), (COLORS[4], "ingress_peak", "CHA ingress")):
    fill.plot([r["burst"] for r in x], [r[key] for r in x], color=color, label=name, **LINE)
fill.set(xlabel="Writes in one burst (one CHA)", ylabel="Highest level (entries)", ylim=(0, 70), xlim=(0, 330))
legend(fill, "Queue")

x = rows("tor-levels.csv")
share.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=COLORS[1], label="writes in one TOR", **LINE)
share.axvline(26, color="gray", ls="--", lw=.8)
share.text(25.4, 50, "26", fontsize=7, ha="right")
share.set(xlabel="Level N (entries)", ylabel="Time with at least N entries (%)", ylim=(0, 104), xlim=(0, 32))
legend(share, "4 writers, one CHA")

data = rows("throughput.csv")
floods = [("1 writer, 1.0 GB/s, not full", "one writer, below the limit"), ("1 writer, all CHAs", "one writer, one full bank"), ("10 readers, all CHAs", "10 readers, one bank")]
targets = [("L3 hit", "L3 hit"), ("DDR5", "DDR5"), ("HBM, other channel", "HBM, other\nchan."), ("HBM, same pseudo-channel, other bank", "HBM, other\nbank")]


def value(flood, target):
    return next(r["reads_per_us"] for r in data if r["flood"] == flood and r["target"] == target)


for k, (key, name) in enumerate(floods):
    victim.bar([i + (k - 1) * .27 for i in range(len(targets))], [100 * value(key, t) / value("idle", t) for t, _ in targets], .25, color=COLORS[k], label=name)
victim.set_xticks(range(len(targets)), [n for _, n in targets], fontsize=5)
victim.axhline(100, color="gray", ls="--", lw=.8)
victim.set(xlabel="What the other core reads", ylabel="Read throughput left (%)", ylim=(0, 115))
legend(victim, "Load", 1)
save(fig)
