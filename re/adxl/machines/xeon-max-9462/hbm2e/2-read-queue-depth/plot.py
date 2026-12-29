# Entries in the read queue, for different numbers of banks and readers.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, log_axis, panels, rows, save

data = rows("levels.csv")
fig, (share, top) = panels(2, 6.6)
banks = sorted({r["banks"] for r in data})
readers = sorted({r["readers"] for r in data})
for color, b in zip(COLORS, banks):
    x = [r for r in data if r["banks"] == b and r["readers"] == readers[-1] and r["level"] <= 40]
    share.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=color, label=f"{b:g}", **LINE)
    y = [max(r["level"] for r in data if r["banks"] == b and r["readers"] == n and r["share_of_cycles"] > 0) for n in readers]
    top.plot(readers, y, color=color, label=f"{b:g}", **LINE)
share.set(xlabel="Queue level N (entries)", ylabel="Time with at least N entries (%)", ylim=(0, 103), xlim=(0, 40))
top.axhline(35, color="gray", ls="--", lw=.8)
top.text(15, 35.6, "35", fontsize=7, ha="right")
top.set(xlabel="Reader threads", ylabel="Highest level seen (entries)", ylim=(0, 40))
legend(share, "Banks used (15 readers)", 3)
legend(top, "Banks used", 3)
save(fig)
