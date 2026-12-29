# Refresh interval, and time that writes wait in the queue.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, DDR5, LINE, legend, log_axis, panels, rows, save

interval = 1.955 if DDR5 else 3.90       # us between refreshes of one bank, from the counter
fig, (ref, wait) = panels(2, 6.6)
gaps = [r["time_between_slow_reads_us"] for r in rows("refresh-gaps.csv")]
ref.hist([g for g in gaps if g < 10], bins=100, color=COLORS[0], label="slow reads")
ref.axvline(interval, color=COLORS[2], ls="--", lw=.8, label=f"refresh counter: {interval:.2f} us")
ref.set(xlabel="Time between slow reads to one bank (us)", ylabel="Count", xlim=(0, 10))
legend(ref, "Idle channel, reads to one bank")
data = rows("residence.csv")
for color, n in zip(COLORS, sorted({r["readers"] for r in data})):
    x = [r for r in data if r["readers"] == n]
    wait.plot([r["time_between_writes_us"] for r in x], [r["time_in_queue_us"] for r in x], color=color,
              label=f"{n:g} ({100 * x[0]['reads_pending']:.1f}%)", **LINE)
log_axis(wait.xaxis)
wait.axhline(3.90 / 2, color="gray", ls="--", lw=.8)
wait.text(16, 1.90 if DDR5 else 1.99, "half of 3.9 us", fontsize=7, ha="right", va="top" if DDR5 else "bottom")
wait.set(xlabel="Time between writes (us)", ylabel="Average time in the write queue (us)", ylim=(0, 4))
legend(wait, "Readers (time with reads pending)")
save(fig)
