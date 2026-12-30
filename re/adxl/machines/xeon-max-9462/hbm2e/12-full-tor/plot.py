# How often the TOR of one CHA holds at least N entries.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, log_axis, panels, rows, save

fig, (ax,) = panels(1, width=4.2)
data = rows("levels.csv")
for color, case, kind, name in ((COLORS[0], "4 writers", "all", "4 writers"), (COLORS[1], "8 readers", "all", "8 readers"),
                                (COLORS[4], "4 writers, 1 evictor", "all", "4 writers, 1 evictor"),
                                (COLORS[3], "4 writers, 1 evictor", "non-temporal writes", "the same, writes only")):
    x = [r for r in data if r["case"] == case and r["requests"] == kind and r["share_of_cycles"] > 1e-6]
    ax.plot([r["level"] for r in x], [100 * r["share_of_cycles"] for r in x], color=color, label=name, **LINE)
ax.axvline(26, color="gray", ls="--", lw=.8)
ax.set(xlabel="Level N (entries in one TOR)", ylabel="Time with at least N entries (%)", xlim=(15, 32))
log_axis(ax.yaxis, subs=())
legend(ax, "Load on one CHA")
save(fig)
