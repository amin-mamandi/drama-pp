# Latency of a second read against its delay after the first read.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, DDR5, LINE, legend, log_axis, panels, rows, save

data = rows("latency.csv")
fig, axes = panels(2, 6.6)
names = {"same_row": "same row", "other_row": "other row, same bank", "other_bank": "other bank"}
for ax, n in zip(axes, (0, 6)):
    for color, (key, name) in zip(COLORS, names.items()):
        x = [r for r in data if r["pair"] == key and r["background_readers"] == n and r["delay_ns"] <= 200]
        ax.plot([r["delay_ns"] for r in x], [r["median_ns"] for r in x], color=color, label=name, **LINE)
    ax.set(xlabel="Delay after the first read (ns)", ylabel="Latency of the second read (ns)", ylim=(100, 260 if DDR5 else 185))
    legend(ax, "Idle channel" if n == 0 else "6 readers on the other banks")
save(fig)

# Second figure: does the policy adapt? Activations per read against the reads per visit of a row.
fig, (ax,) = panels(1, 3.4)
data = rows("adapt.csv")
for color, n in zip(COLORS, sorted({r["interval_ns"] for r in data})):
    x = [r for r in data if r["interval_ns"] == n]
    ax.plot([r["reads_per_visit"] for r in x], [r["activations_per_read"] for r in x], color=color, label=f"{n:g} ns", **LINE)
log_axis(ax.xaxis)
ax.axhline(1, color="gray", ls="--", lw=.8)
ax.set(xlabel="Reads of one row before the next row", ylabel="Row activations per read", ylim=(0, 1.2))
legend(ax, "One read every")
save(fig, "plot-adapt.pdf")
