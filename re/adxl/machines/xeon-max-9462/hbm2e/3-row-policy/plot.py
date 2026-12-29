# Latency of a second read against its delay after the first read.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, log_axis, panels, rows, save

data = rows("latency.csv")
fig, axes = panels(2, 6.6)
names = {"same_row": "same row", "other_row": "other row, same bank", "other_bank": "other bank"}
for ax, n in zip(axes, (0, 6)):
    for color, (key, name) in zip(COLORS, names.items()):
        x = [r for r in data if r["pair"] == key and r["background_readers"] == n and r["delay_ns"] <= 200]
        ax.plot([r["delay_ns"] for r in x], [r["median_ns"] for r in x], color=color, label=name, **LINE)
    ax.set(xlabel="Delay after the first read (ns)", ylabel="Latency of the second read (ns)", ylim=(100, 185))
    legend(ax, "Idle channel" if n == 0 else "6 readers on the other banks")
save(fig)
