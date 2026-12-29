# Write queue of pseudo-channel B, for different loads on pseudo-channel A.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, DDR5, LINE, legend, log_axis, panels, rows, save

data = [r for r in rows("levels.csv") if r["pch"] == "B"]
names = {"none": "no load", "reads": "A: reads", "reads+slow_writes": "A: reads, slow writes",
         "reads+fast_writes": "A: reads, fast writes", "C:reads+fast_writes": "control: other channel"}
order = [COLORS[0], COLORS[1], COLORS[6], COLORS[2], COLORS[4]]
fig, (share, period) = panels(2, 6.6)
for color, (key, name) in zip(order, names.items()):
    x = [r for r in data if r["load_on_a"] == key and r["b_gap_cycles"] == 250]
    share.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=color, lw=1.1, label=name)
share.set(xlabel="Queue level N in B (entries)", ylabel="Time with at least N entries (%)", xlim=(0, 50), ylim=(0, 103))
legend(share, "Extra load; B: reads and 0.69 GB/s writes")
for k, (gap, name) in enumerate(((400, "0.43"), (250, "0.69"))):
    if DDR5:        # the queue does not empty between drains, so show its average level
        y = [sum(r["share_of_cycles"] for r in data if r["load_on_a"] == key and r["b_gap_cycles"] == gap) for key in names]
    else:
        y = [next(1 / r["rises_per_us"] for r in data if r["load_on_a"] == key and r["b_gap_cycles"] == gap and r["level"] == 4) for key in names]
    period.bar([i + (k - .5) * .38 for i in range(len(y))], y, .36, color=COLORS[k], label=name)
period.set_xticks(range(len(names)), ["none", "A: reads", "A: slow\nwrites", "A: fast\nwrites", "other\nchannel"], fontsize=6.5)
period.set(xlabel="Extra load", ylabel="Average entries in the queue of B" if DDR5 else "Time between drains of B (us)")
legend(period, "Write rate of B (GB/s)")
save(fig)
