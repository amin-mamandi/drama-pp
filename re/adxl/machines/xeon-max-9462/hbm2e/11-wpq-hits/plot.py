# DRAM commands per round for a line that is read, or written again, after a write.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, panels, rows, save

fig, (read, write) = panels(2)
data = rows("hits.csv")
for ax, case, key, label, base, y in ((read, "write, read it", "read_commands", "Read commands per round", 2, "one line"),
                                      (write, "write, write it again", "write_commands", "Write commands per round", 4, "two lines")):
    for color, n in zip((COLORS[3], COLORS[0], COLORS[1]), (0, 4, 11)):
        x = [r for r in data if r["readers"] == n and r["case"] == case]
        ax.plot([r["delay_us"] for r in x], [r[key] for r in x], color=color, label=f"{n} readers", **LINE)
    ax.axhline(base, color="gray", ls="--", lw=.8)
    ax.text(10, base + .05, y, fontsize=6.5, ha="right")
    ax.set(xlabel="Time after the first write (us)", ylabel=label, ylim=(0, base * 1.12), xlim=(0, 10.4))
    legend(ax, "Readers in other banks")
save(fig)
